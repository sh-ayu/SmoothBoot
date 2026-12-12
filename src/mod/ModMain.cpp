#include "core/BootReport.hpp"
#include "core/Config.hpp"
#include "mod/LoaderHooks.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>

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

class Mod {
public:
    bool load();
    bool enable();
    bool disable();
    bool unload();

private:
    void loadConfig();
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
    mSelf = ll::mod::NativeMod::current();
    if (!mSelf) return false;
    loadConfig();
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
