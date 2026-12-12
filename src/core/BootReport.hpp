#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sb {

struct ModEnableRecord {
    std::string   name;
    double        enableMs = 0;
    std::uint32_t pauses   = 0; // GlobalThreadPauser instances created while this mod was enabling
    double        pauseMs  = 0; // time spent creating those pausers
    bool          ok       = true;
};

struct BootRun {
    std::string   timestamp;            // local time, "YYYY-MM-DD HH:MM:SS"
    bool          fastPauser      = false;
    std::uint32_t modCount        = 0;
    double        totalMs         = 0;  // process creation -> MinecraftGame::_InitComplete returned
    double        processToLoadMs = 0;  // process creation -> SmoothBoot load()
    double        loadToInitMs    = 0;  // SmoothBoot load() -> _InitComplete entered (vanilla init)
    double        enableMs        = 0;  // first mod enable started -> last mod enable finished
    double        initCompleteMs  = 0;  // whole _InitComplete (mod enabling + vanilla work)
    std::uint32_t pauserCount     = 0;
    double        pauserMs        = 0;  // time inside GlobalThreadPauser constructors
    double        pauserHoldMs    = 0;  // constructor start -> destructor end
    double        avgThreads      = 0;  // threads suspended per pauser
};

std::string            csvHeader();
std::string            toCsvRow(BootRun const& run);
std::optional<BootRun> parseCsvRow(std::string const& line);

std::string modCsvHeader();
std::string toModCsvRow(ModEnableRecord const& rec);

// Up to `count` records, slowest first.
std::vector<ModEnableRecord> slowestMods(std::vector<ModEnableRecord> records, std::size_t count);

// Latest run in `history` with the given fastPauser setting, preferring one with the same mod count.
std::optional<BootRun> findBaseline(std::vector<BootRun> const& history, std::uint32_t modCount, bool fastPauser);

// Keeps the header (first line) and the last `limit` data lines.
std::vector<std::string> trimHistory(std::vector<std::string> lines, std::size_t limit);

std::string formatSeconds(double ms);
std::string formatDelta(double fromMs, double toMs);

std::string summaryLine(BootRun const& run);
std::string comparisonLine(char const* label, BootRun const& base, BootRun const& run);

} // namespace sb
