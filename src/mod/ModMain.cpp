#include "core/BootReport.hpp"
#include "core/Config.hpp"
#include "mod/LoaderHooks.hpp"
#include "mod/StartupProbe.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>

#include <windows.h>

namespace sb {
namespace {

std::vector<std::string> readLines(std::filesystem::path const& path) {
    std::vector<std::string> lines;
    std::ifstream            in(path, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(std::move(line));
    }
    return lines;
}

void writeLinesAtomic(std::filesystem::path const& path, std::vector<std::string> const& lines) {
    auto tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        for (auto const& l : lines) out << l << '\n';
    }
    std::filesystem::rename(tmp, path);
}

std::string narrow(std::wstring const& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n > 0 ? n : 0), ' ');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string ms(double v) { return std::to_string(static_cast<long long>(v + 0.5)) + "ms"; }

class Mod {
public:
    bool load();
    bool enable();
    bool disable();
    bool unload();

private:
    void loadConfig();
    void reportStartup(probe::StartupSnapshot const& snap);
    void onBootFinished(hooks::BootResult const& result);

    std::shared_ptr<ll::mod::NativeMod> mSelf;
    Config                              mConfig;
    bool                                mInstalled = false;
};

Mod mod;

void Mod::loadConfig() {
    auto& log  = mSelf->getLogger();
    auto  path = mSelf->getConfigDir() / "config.json";
    try {
        if (!std::filesystem::exists(path)) {
            std::filesystem::create_directories(path.parent_path());
            writeLinesAtomic(path, {defaultConfigText()});
            log.info("Created {}", path.string());
        }
        std::ifstream      in(path, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        auto parsed = parseConfig(text.str());
        for (auto const& w : parsed.warnings) log.warn("config.json: {}", w);
        mConfig = parsed.config;
    } catch (std::exception const& e) {
        log.warn("Could not read config.json ({}); using defaults", e.what());
        mConfig = Config{};
    }
}

bool Mod::load() {
    // Taken first, before SmoothBoot does any work of its own.
    auto snapshot = probe::capture();
    mSelf         = ll::mod::NativeMod::current();
    if (!mSelf) return false;
    loadConfig();
    if (mConfig.measure) reportStartup(snapshot);
    auto& log = mSelf->getLogger();

    // Hooks go in during load(): LeviLamina has not started enabling mods yet, so SmoothBoot sees
    // every mod's enable() and every thread pause that happens there.
    auto r = hooks::install(mConfig, [this](hooks::BootResult const& result) { onBootFinished(result); });
    mInstalled = true;
    log.info(
        "hooks: threadPauser={} modEnable={} initComplete={} | measure={} fastThreadPauser={}{}",
        r.pauser,
        r.modEnable,
        r.initComplete,
        mConfig.measure,
        mConfig.fastThreadPauser,
        mConfig.fastThreadPauser && !r.fastAllowed ? " (unavailable: " + r.fastReason + ")" : std::string{}
    );
    return true;
}

void Mod::reportStartup(probe::StartupSnapshot const& snap) {
    auto& log = mSelf->getLogger();
    log.info(
        "before mods: process age {} | process CPU {} | {} threads",
        ms(snap.nowMs),
        ms(snap.processCpuMs),
        snap.threads.size()
    );
    if (!snap.threads.empty()) {
        auto const& main = snap.threads.front();
        log.info("first thread (created +{}): CPU {}", ms(main.createdMs), ms(main.cpuMs));
    }
    if (!snap.moduleTimesValid) {
        log.info("module load times unavailable: {}", snap.moduleTimesReason);
        return;
    }

    // Milestones and the largest gaps between consecutive module loads.
    std::string milestones;
    for (auto const& m : snap.modules) {
        auto name = narrow(m.name);
        bool key  = &m == &snap.modules.front() || _wcsicmp(m.name.c_str(), L"PreLoader.dll") == 0
                || _wcsicmp(m.name.c_str(), L"LeviLamina.dll") == 0 || _wcsicmp(m.name.c_str(), L"SmoothBoot.dll") == 0;
        if (key) milestones += (milestones.empty() ? "" : ", ") + name + " +" + ms(m.offsetMs);
    }
    log.info("module milestones: {} (of {} modules)", milestones, snap.modules.size());

    struct Gap {
        double      ms;
        std::size_t idx;
    };
    std::vector<Gap> gaps;
    for (std::size_t i = 1; i < snap.modules.size(); ++i) {
        gaps.push_back({snap.modules[i].offsetMs - snap.modules[i - 1].offsetMs, i});
    }
    std::sort(gaps.begin(), gaps.end(), [](auto const& a, auto const& b) { return a.ms > b.ms; });
    std::string gapText;
    for (std::size_t i = 0; i < gaps.size() && i < 5; ++i) {
        auto const& g = gaps[i];
        gapText += (gapText.empty() ? "" : ", ") + ms(g.ms) + " before " + narrow(snap.modules[g.idx].name)
                 + " (after " + narrow(snap.modules[g.idx - 1].name) + ")";
    }
    log.info("largest gaps between module loads: {}", gapText);

    try {
        auto dir = mSelf->getDataDir();
        std::filesystem::create_directories(dir);
        std::vector<std::string> lines{"offsetMs,module,path"};
        for (auto const& m : snap.modules) {
            lines.push_back(std::to_string(m.offsetMs) + "," + narrow(m.name) + ",\"" + narrow(m.path) + "\"");
        }
        writeLinesAtomic(dir / "boot_modules.csv", lines);
        std::vector<std::string> tl{"createdMs,threadId,cpuMs"};
        for (auto const& th : snap.threads) {
            tl.push_back(std::to_string(th.createdMs) + "," + std::to_string(th.id) + "," + std::to_string(th.cpuMs));
        }
        writeLinesAtomic(dir / "boot_threads.csv", tl);
    } catch (std::exception const& e) {
        log.warn("could not save startup timeline: {}", e.what());
    }
}

bool Mod::enable() { return true; }

bool Mod::disable() {
    // Startup is over by the time a user can disable the mod; make sure nothing stays patched.
    hooks::disableFastPauser();
    return true;
}

bool Mod::unload() {
    if (mInstalled) {
        hooks::uninstall();
        mInstalled = false;
    }
    return true;
}

void Mod::onBootFinished(hooks::BootResult const& result) {
    auto& log = mSelf->getLogger();
    auto& run = result.run;
    log.info("{}", summaryLine(run));
    if (!result.perModTiming) {
        log.warn("per-mod timing unavailable (Mod::onEnable hook did not fire); enable time = whole _InitComplete");
    }

    if (mConfig.logSlowestMods > 0 && result.perModTiming) {
        std::string list;
        for (auto const& m : slowestMods(result.mods, static_cast<std::size_t>(mConfig.logSlowestMods))) {
            if (!list.empty()) list += ", ";
            list += m.name + " " + formatSeconds(m.enableMs) + " (" + std::to_string(m.pauses) + " pauses "
                  + formatSeconds(m.pauseMs) + ")";
        }
        log.info("slowest mod enables: {}", list);
    }

    try {
        auto dir = mSelf->getDataDir();
        std::filesystem::create_directories(dir);
        auto historyPath = dir / "boot_history.csv";

        auto                 lines = readLines(historyPath);
        std::vector<BootRun> history;
        for (auto const& l : lines) {
            if (auto r = parseCsvRow(l)) history.push_back(*r);
        }
        if (auto same = findBaseline(history, run.modCount, run.fastPauser)) {
            log.info("{}", comparisonLine("previous run", *same, run));
        }
        if (auto other = findBaseline(history, run.modCount, !run.fastPauser)) {
            log.info("{}", comparisonLine("last run with the other setting", *other, run));
        }

        if (lines.empty() || lines.front() != csvHeader()) {
            std::vector<std::string> fresh{csvHeader()};
            for (auto const& r : history) fresh.push_back(toCsvRow(r));
            lines = std::move(fresh);
        }
        lines.push_back(toCsvRow(run));
        writeLinesAtomic(historyPath, trimHistory(std::move(lines), static_cast<std::size_t>(mConfig.historyLimit)));

        std::vector<std::string> modLines{modCsvHeader()};
        for (auto const& m : result.mods) modLines.push_back(toModCsvRow(m));
        writeLinesAtomic(dir / "boot_last_mods.csv", modLines);
        log.info("saved {}", historyPath.string());
    } catch (std::exception const& e) {
        log.warn("could not save boot history: {}", e.what());
    }
}

} // namespace
} // namespace sb

LL_REGISTER_MOD(sb::Mod, sb::mod)
