#include "mod/LoaderHooks.hpp"

#include "mod/FastPauser.hpp"

#include <atomic>
#include <chrono>
#include <ctime>
#include <mutex>
#include <new>
#include <thread>

#include <ll/api/Expected.h>
#include <ll/api/Versions.h>
#include <ll/api/memory/Hook.h>
#include <ll/api/mod/Mod.h>
#include <mc/client/game/MinecraftGame.h>

#include <windows.h>

namespace sb::hooks {
namespace {

using Clock     = std::chrono::steady_clock;
using PausedIds = std::vector<std::thread::id>; // layout of ll::thread::GlobalThreadPauser (26.60.x)

std::uint64_t nowNs() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count()
    );
}
double nsToMs(std::uint64_t ns) { return static_cast<double>(ns) / 1e6; }

// ---- lifetime -------------------------------------------------------------------------------

std::atomic<int> gInFlight{0};
struct InFlight {
    InFlight() noexcept { gInFlight.fetch_add(1, std::memory_order_acq_rel); }
    ~InFlight() noexcept { gInFlight.fetch_sub(1, std::memory_order_acq_rel); }
    InFlight(InFlight const&)            = delete;
    InFlight& operator=(InFlight const&) = delete;
};

// ---- state ----------------------------------------------------------------------------------

std::atomic<bool> gRecording{false};     // collect timings until the first _InitComplete returns
std::atomic<bool> gFastRequested{false}; // config on + environment checks passed
std::atomic<bool> gFastActive{false};    // only inside the first _InitComplete (mod enabling)
std::atomic<bool> gBootDone{false};

std::atomic<std::uint64_t> gPauserCount{0};
std::atomic<std::uint64_t> gPauserNs{0};
std::atomic<std::uint64_t> gHoldNs{0};
std::atomic<std::uint64_t> gThreadsSum{0};

thread_local std::uint64_t tlHoldStart = 0;
thread_local int           tlDepth     = 0;

double        gProcessToLoadMs = 0;
std::uint64_t gLoadNs          = 0;
std::uint64_t gInitEnterNs     = 0;

std::mutex                   gModsMutex;
std::vector<ModEnableRecord> gMods;
std::uint64_t                gFirstEnableNs = 0;
std::uint64_t                gLastEnableNs  = 0;

std::function<void(BootResult const&)> gOnBootFinished;

// ---- GlobalThreadPauser ---------------------------------------------------------------------

constexpr char kPauserCtor[] = "??0GlobalThreadPauser@thread@ll@@QEAA@XZ";
constexpr char kPauserDtor[] = "??1GlobalThreadPauser@thread@ll@@QEAA@XZ";

using CtorFn = void* (*)(void*);
using DtorFn = void (*)(void*);

void*  gCtorTarget = nullptr;
void*  gDtorTarget = nullptr;
CtorFn gOrigCtor   = nullptr;
DtorFn gOrigDtor   = nullptr;
bool   gCtorHooked = false;
bool   gDtorHooked = false;

void* pauserCtorDetour(void* self) {
    InFlight      guard;
    bool const    record = gRecording.load(std::memory_order_relaxed);
    std::uint64_t t0     = record ? nowNs() : 0;
    bool          done   = false;

    if (gFastActive.load(std::memory_order_acquire)) {
        PausedIds* ids = nullptr;
        try {
            ids = new (self) PausedIds();
            // Allocate before anything is suspended so a suspended thread holding a heap lock
            // cannot block us.
            ids->reserve(4096);
            done = fast::suspendOtherThreads(*ids);
        } catch (...) {
            done = false;
        }
        if (!done && ids) ids->~PausedIds();
    }
    if (!done) gOrigCtor(self);

    if (record) {
        gPauserCount.fetch_add(1, std::memory_order_relaxed);
        gPauserNs.fetch_add(nowNs() - t0, std::memory_order_relaxed);
        gThreadsSum.fetch_add(static_cast<PausedIds*>(self)->size(), std::memory_order_relaxed);
        if (tlDepth++ == 0) tlHoldStart = t0;
    }
    return self;
}

void pauserDtorDetour(void* self) {
    InFlight guard;
    gOrigDtor(self);
    if (tlDepth > 0 && --tlDepth == 0 && tlHoldStart != 0) {
        gHoldNs.fetch_add(nowNs() - tlHoldStart, std::memory_order_relaxed);
        tlHoldStart = 0;
    }
}

// ---- ll::mod::Mod::onEnable -----------------------------------------------------------------

using OnEnableFn = ll::Expected<> (ll::mod::Mod::*)();
static_assert(sizeof(OnEnableFn) == sizeof(void*), "single-inheritance member pointer expected");

struct ModEnableShim : ll::mod::Mod {
    ll::Expected<> detour();
    static OnEnableFn target() { return static_cast<OnEnableFn>(&ModEnableShim::onEnable); }
};

void*      gOnEnableTarget = nullptr;
OnEnableFn gOrigOnEnable   = nullptr;
bool       gOnEnableHooked = false;

ll::Expected<> ModEnableShim::detour() {
    InFlight guard;
    auto*    self = static_cast<ll::mod::Mod*>(this);
    if (!gRecording.load(std::memory_order_relaxed)) return (self->*gOrigOnEnable)();

    auto const pc0 = gPauserCount.load(std::memory_order_relaxed);
    auto const pn0 = gPauserNs.load(std::memory_order_relaxed);
    auto const t0  = nowNs();
    auto       res = (self->*gOrigOnEnable)();
    auto const t1  = nowNs();

    try {
        ModEnableRecord rec;
        rec.name     = self->getName();
        rec.enableMs = nsToMs(t1 - t0);
        rec.pauses   = static_cast<std::uint32_t>(gPauserCount.load(std::memory_order_relaxed) - pc0);
        rec.pauseMs  = nsToMs(gPauserNs.load(std::memory_order_relaxed) - pn0);
        rec.ok       = res.has_value();
        std::lock_guard lock(gModsMutex);
        if (gFirstEnableNs == 0) gFirstEnableNs = t0;
        gLastEnableNs = t1;
        gMods.push_back(std::move(rec));
    } catch (...) {}
    return res;
}

// ---- MinecraftGame::_InitComplete -----------------------------------------------------------

std::string localTimestamp() {
    std::time_t t = std::time(nullptr);
    std::tm     tm{};
    localtime_s(&tm, &t);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

void onInitCompleteExit(std::uint64_t exitNs) {
    gFastActive.store(false, std::memory_order_release);
    bool const wasRecording = gRecording.exchange(false, std::memory_order_acq_rel);
    if (!wasRecording || !gOnBootFinished) return;

    BootResult result;
    auto&      run      = result.run;
    run.timestamp       = localTimestamp();
    run.fastPauser      = gFastRequested.load(std::memory_order_relaxed);
    run.processToLoadMs = gProcessToLoadMs;
    run.loadToInitMs    = nsToMs(gInitEnterNs - gLoadNs);
    run.initCompleteMs  = nsToMs(exitNs - gInitEnterNs);
    run.totalMs         = gProcessToLoadMs + nsToMs(exitNs - gLoadNs);
    run.pauserCount     = static_cast<std::uint32_t>(gPauserCount.load());
    run.pauserMs        = nsToMs(gPauserNs.load());
    run.pauserHoldMs    = nsToMs(gHoldNs.load());
    run.avgThreads      = run.pauserCount ? static_cast<double>(gThreadsSum.load()) / run.pauserCount : 0.0;
    {
        std::lock_guard lock(gModsMutex);
        result.mods         = gMods;
        result.perModTiming = !gMods.empty();
        run.modCount        = static_cast<std::uint32_t>(gMods.size());
        run.enableMs        = gMods.empty() ? run.initCompleteMs : nsToMs(gLastEnableNs - gFirstEnableNs);
    }
    try {
        gOnBootFinished(result);
    } catch (...) {}
}

LL_TYPE_INSTANCE_HOOK(
    InitCompleteHook,
    ll::memory::HookPriority::Highest,
    MinecraftGame,
    &MinecraftGame::_InitComplete,
    void
) {
    InFlight   guard;
    bool const first = !gBootDone.exchange(true, std::memory_order_acq_rel);
    if (first) {
        gInitEnterNs = nowNs();
        gFastActive.store(gFastRequested.load(std::memory_order_relaxed), std::memory_order_release);
    }
    origin();
    if (first) onInitCompleteExit(nowNs());
}
bool gInitHooked = false;

// ---- helpers --------------------------------------------------------------------------------

double processAgeMs() {
    FILETIME created{}, exited{}, kernel{}, user{}, now{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    GetSystemTimePreciseAsFileTime(&now);
    auto toU64 = [](FILETIME const& f) {
        return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
    };
    auto c = toU64(created), n = toU64(now);
    return n > c ? static_cast<double>(n - c) / 10000.0 : 0.0;
}

template <class Fn>
bool hookRaw(void* target, Fn detour, Fn* original) {
    if (!target) return false;
    return ll::memory::hook(
               target,
               reinterpret_cast<ll::memory::FuncPtr>(detour),
               reinterpret_cast<ll::memory::FuncPtr*>(original),
               ll::memory::HookPriority::Highest,
               false
           )
        == 0;
}

} // namespace

InstallResult install(Config const& config, std::function<void(BootResult const&)> onBootFinished) {
    InstallResult result;
    gProcessToLoadMs = processAgeMs();
    gLoadNs          = nowNs();
    gOnBootFinished  = std::move(onBootFinished);

    // Fast pauser preconditions: the replacement constructs GlobalThreadPauser's only member,
    // whose layout was checked against the LeviLamina 26.60 headers.
    auto const version = ll::getLoaderVersion();
    if (version.major != 26 || version.minor != 60) {
        result.fastReason = "LeviLamina " + version.to_string() + " is not 26.60.x";
    } else if (!fast::init()) {
        result.fastReason = "ntdll!NtGetNextThread is unavailable";
    } else {
        result.fastAllowed = true;
    }
    bool const wantFast = config.fastThreadPauser && result.fastAllowed;
    bool const needAny  = config.measure || wantFast;
    if (!needAny) return result;

    if (auto ll = GetModuleHandleW(L"LeviLamina.dll")) {
        gCtorTarget = reinterpret_cast<void*>(GetProcAddress(ll, kPauserCtor));
        gDtorTarget = reinterpret_cast<void*>(GetProcAddress(ll, kPauserDtor));
    }
    gCtorHooked = hookRaw<CtorFn>(gCtorTarget, &pauserCtorDetour, &gOrigCtor);
    if (gCtorHooked) {
        gDtorHooked = hookRaw<DtorFn>(gDtorTarget, &pauserDtorDetour, &gOrigDtor);
        if (!gDtorHooked) {
            ll::memory::unhook(gCtorTarget, reinterpret_cast<ll::memory::FuncPtr>(&pauserCtorDetour), false);
            gCtorHooked = false;
        }
    }
    result.pauser = gCtorHooked && gDtorHooked;
    if (!result.pauser && wantFast) {
        result.fastAllowed = false;
        result.fastReason  = "GlobalThreadPauser exports were not found";
    }

    if (config.measure) {
        gOnEnableTarget = ll::memory::toFuncPtr(ModEnableShim::target());
        gOnEnableHooked = ll::memory::hook(
                              gOnEnableTarget,
                              ll::memory::toFuncPtr(&ModEnableShim::detour),
                              reinterpret_cast<ll::memory::FuncPtr*>(&gOrigOnEnable),
                              ll::memory::HookPriority::Highest,
                              false
                          )
                       == 0;
        result.modEnable = gOnEnableHooked;
    }

    gInitHooked         = InitCompleteHook::hook(false) == 0;
    result.initComplete = gInitHooked;

    gFastRequested.store(wantFast && result.pauser && gInitHooked, std::memory_order_relaxed);
    gRecording.store(config.measure && gInitHooked, std::memory_order_relaxed);
    return result;
}

void disableFastPauser() {
    gFastRequested.store(false, std::memory_order_relaxed);
    gFastActive.store(false, std::memory_order_release);
}

void uninstall() {
    disableFastPauser();
    gRecording.store(false, std::memory_order_relaxed);

    if (gInitHooked) {
        InitCompleteHook::unhook();
        gInitHooked = false;
    }
    if (gOnEnableHooked) {
        ll::memory::unhook(gOnEnableTarget, ll::memory::toFuncPtr(&ModEnableShim::detour));
        gOnEnableHooked = false;
    }
    if (gCtorHooked) {
        ll::memory::unhook(gCtorTarget, reinterpret_cast<ll::memory::FuncPtr>(&pauserCtorDetour));
        gCtorHooked = false;
    }
    if (gDtorHooked) {
        ll::memory::unhook(gDtorTarget, reinterpret_cast<ll::memory::FuncPtr>(&pauserDtorDetour));
        gDtorHooked = false;
    }

    auto const deadline = Clock::now() + std::chrono::seconds(5);
    while (gInFlight.load(std::memory_order_acquire) != 0 && Clock::now() < deadline) {
        std::this_thread::yield();
    }
    gOnBootFinished = nullptr;
}

} // namespace sb::hooks
