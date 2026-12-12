#include "mod/StartupProbe.hpp"

#include <algorithm>
#include <cstring>

#include <windows.h>
#include <winternl.h>

namespace sb::probe {
namespace {

std::uint64_t toU64(FILETIME const& f) { return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
double        ticksToMs(std::int64_t t) { return static_cast<double>(t) / 10000.0; }

using RtlGetVersionFn   = LONG(NTAPI*)(PRTL_OSVERSIONINFOW);
using NtGetNextThreadFn = LONG(NTAPI*)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

DWORD windowsBuild() {
    auto ntdll = GetModuleHandleW(L"ntdll.dll");
    auto fn    = ntdll ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
    if (!fn) return 0;
    RTL_OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof(v);
    return fn(&v) == 0 ? v.dwBuildNumber : 0;
}

// LDR_DATA_TABLE_ENTRY (x64, Windows 8 / build 9200 and later):
//   +0x010 InMemoryOrderLinks, +0x048 FullDllName, +0x058 BaseDllName, +0x100 LoadTime.
// These offsets are not documented API, so every value is range-checked before use.
constexpr std::size_t kInMemoryLinks = 0x10;
constexpr std::size_t kFullName      = 0x48;
constexpr std::size_t kBaseName      = 0x58;
constexpr std::size_t kLoadTime      = 0x100;

std::wstring readUnicode(std::byte const* entry, std::size_t offset) {
    UNICODE_STRING s{};
    std::memcpy(&s, entry + offset, sizeof(s));
    if (!s.Buffer || s.Length == 0 || s.Length > 4096) return {};
    return std::wstring(s.Buffer, s.Length / sizeof(wchar_t));
}

void captureModules(StartupSnapshot& snap, std::uint64_t created, std::uint64_t now) {
    if (windowsBuild() < 9200) {
        snap.moduleTimesReason = "Windows build is older than 9200";
        return;
    }
    auto* peb = NtCurrentTeb()->ProcessEnvironmentBlock;
    if (!peb || !peb->Ldr) {
        snap.moduleTimesReason = "PEB loader data is unavailable";
        return;
    }
    // Reading the list without the loader lock: SmoothBoot runs during mod loading, when other
    // threads may still load DLLs. Limit the walk and copy only plain fields.
    auto* head  = &peb->Ldr->InMemoryOrderModuleList;
    int   total = 0, valid = 0;
    for (auto* link = head->Flink; link && link != head && total < 2048; link = link->Flink, ++total) {
        auto const*   entry = reinterpret_cast<std::byte const*>(link) - kInMemoryLinks;
        std::uint64_t loadTime;
        std::memcpy(&loadTime, entry + kLoadTime, sizeof(loadTime));
        if (loadTime < created || loadTime > now) continue;
        ++valid;
        snap.modules.push_back({
            readUnicode(entry, kBaseName),
            readUnicode(entry, kFullName),
            ticksToMs(static_cast<std::int64_t>(loadTime - created)),
        });
    }
    // Every module of this process was loaded after it was created, so a layout mismatch shows up
    // as most timestamps falling outside that range.
    if (total == 0 || valid * 10 < total * 9) {
        snap.modules.clear();
        snap.moduleTimesReason = "LoadTime check failed (" + std::to_string(valid) + "/" + std::to_string(total)
                               + " in range)";
        return;
    }
    snap.moduleTimesValid = true;
    std::stable_sort(snap.modules.begin(), snap.modules.end(), [](auto const& a, auto const& b) {
        return a.offsetMs < b.offsetMs;
    });
}

void captureThreads(StartupSnapshot& snap, std::uint64_t created) {
    auto ntdll = GetModuleHandleW(L"ntdll.dll");
    auto next  = ntdll ? reinterpret_cast<NtGetNextThreadFn>(GetProcAddress(ntdll, "NtGetNextThread")) : nullptr;
    if (!next) return;
    HANDLE current = nullptr;
    for (int i = 0; i < 4096; ++i) {
        HANDLE h      = nullptr;
        LONG   status = next(GetCurrentProcess(), current, THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &h);
        if (current) CloseHandle(current);
        current = nullptr;
        if (status < 0) break;
        current = h;
        FILETIME c{}, e{}, k{}, u{};
        if (!GetThreadTimes(h, &c, &e, &k, &u)) continue;
        auto ct = toU64(c);
        snap.threads.push_back({
            static_cast<std::uint32_t>(GetThreadId(h)),
            ct >= created ? ticksToMs(static_cast<std::int64_t>(ct - created)) : 0.0,
            ticksToMs(static_cast<std::int64_t>(toU64(k) + toU64(u))),
        });
    }
    if (current) CloseHandle(current);
    std::stable_sort(snap.threads.begin(), snap.threads.end(), [](auto const& a, auto const& b) {
        return a.createdMs < b.createdMs;
    });
}

} // namespace

StartupSnapshot capture() {
    StartupSnapshot snap;
    FILETIME        c{}, e{}, k{}, u{}, n{};
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
        snap.moduleTimesReason = "GetProcessTimes failed";
        return snap;
    }
    GetSystemTimePreciseAsFileTime(&n);
    auto created      = toU64(c);
    auto now          = toU64(n);
    snap.nowMs        = now > created ? ticksToMs(static_cast<std::int64_t>(now - created)) : 0.0;
    snap.processCpuMs = ticksToMs(static_cast<std::int64_t>(toU64(k) + toU64(u)));
    try {
        captureModules(snap, created, now);
        captureThreads(snap, created);
    } catch (...) {
        snap.modules.clear();
        snap.moduleTimesValid  = false;
        snap.moduleTimesReason = "exception while reading loader data";
    }
    return snap;
}

} // namespace sb::probe
