#include "core/BootReport.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace sb {
namespace {

std::string fixed(double v, int digits) {
    if (!std::isfinite(v)) v = 0;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    return buf;
}

std::vector<std::string> splitCsv(std::string const& line) {
    std::vector<std::string> out;
    std::string              cur;
    bool                     quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (quoted) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                cur += '"';
                ++i;
            } else if (c == '"') {
                quoted = false;
            } else {
                cur += c;
            }
        } else if (c == '"') {
            quoted = true;
        } else if (c == ',') {
            out.push_back(std::move(cur));
            cur.clear();
        } else if (c != '\r' && c != '\n') {
            cur += c;
        }
    }
    out.push_back(std::move(cur));
    return out;
}

std::string quoteCsv(std::string const& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

bool toDouble(std::string const& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out       = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}

bool toUint(std::string const& s, std::uint32_t& out) {
    double d = 0;
    if (!toDouble(s, d) || d < 0 || d > 4294967295.0) return false;
    out = static_cast<std::uint32_t>(std::llround(d));
    return true;
}

constexpr std::size_t kColumns = 13;

} // namespace

std::string csvHeader() {
    return "timestamp,fastPauser,modCount,totalMs,processToLoadMs,loadToInitMs,enableMs,initCompleteMs,"
           "pauserCount,pauserMs,pauserHoldMs,avgThreads,version";
}

std::string toCsvRow(BootRun const& r) {
    std::ostringstream o;
    o << quoteCsv(r.timestamp) << ',' << (r.fastPauser ? 1 : 0) << ',' << r.modCount << ',' << fixed(r.totalMs, 1)
      << ',' << fixed(r.processToLoadMs, 1) << ',' << fixed(r.loadToInitMs, 1) << ',' << fixed(r.enableMs, 1) << ','
      << fixed(r.initCompleteMs, 1) << ',' << r.pauserCount << ',' << fixed(r.pauserMs, 1) << ','
      << fixed(r.pauserHoldMs, 1) << ',' << fixed(r.avgThreads, 1) << ",1";
    return o.str();
}

std::optional<BootRun> parseCsvRow(std::string const& line) {
    auto f = splitCsv(line);
    if (f.size() < kColumns || f[0] == "timestamp") return std::nullopt;
    BootRun       r;
    std::uint32_t fast = 0;
    r.timestamp        = f[0];
    if (!toUint(f[1], fast) || fast > 1) return std::nullopt;
    r.fastPauser = fast == 1;
    if (!toUint(f[2], r.modCount) || !toDouble(f[3], r.totalMs) || !toDouble(f[4], r.processToLoadMs)
        || !toDouble(f[5], r.loadToInitMs) || !toDouble(f[6], r.enableMs) || !toDouble(f[7], r.initCompleteMs)
        || !toUint(f[8], r.pauserCount) || !toDouble(f[9], r.pauserMs) || !toDouble(f[10], r.pauserHoldMs)
        || !toDouble(f[11], r.avgThreads)) {
        return std::nullopt;
    }
    return r;
}

std::string modCsvHeader() { return "mod,enableMs,pauses,pauseMs,ok"; }

std::string toModCsvRow(ModEnableRecord const& rec) {
    return quoteCsv(rec.name) + ',' + fixed(rec.enableMs, 1) + ',' + std::to_string(rec.pauses) + ','
         + fixed(rec.pauseMs, 1) + ',' + (rec.ok ? "1" : "0");
}

std::vector<ModEnableRecord> slowestMods(std::vector<ModEnableRecord> records, std::size_t count) {
    std::stable_sort(records.begin(), records.end(), [](auto const& a, auto const& b) {
        return a.enableMs > b.enableMs;
    });
    if (records.size() > count) records.resize(count);
    return records;
}

std::optional<BootRun> findBaseline(std::vector<BootRun> const& history, std::uint32_t modCount, bool fastPauser) {
    std::optional<BootRun> anyCount;
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
        if (it->fastPauser != fastPauser) continue;
        if (it->modCount == modCount) return *it;
        if (!anyCount) anyCount = *it;
    }
    return anyCount;
}

std::vector<std::string> trimHistory(std::vector<std::string> lines, std::size_t limit) {
    if (lines.empty() || lines.size() - 1 <= limit) return lines;
    std::vector<std::string> out;
    out.reserve(limit + 1);
    out.push_back(lines.front());
    out.insert(out.end(), lines.end() - static_cast<std::ptrdiff_t>(limit), lines.end());
    return out;
}

std::string formatSeconds(double ms) { return fixed(ms / 1000.0, 2) + "s"; }

std::string formatDelta(double fromMs, double toMs) {
    double d    = toMs - fromMs;
    auto   text = (d >= 0 ? "+" : "") + fixed(d / 1000.0, 2) + "s";
    if (fromMs > 0) text += " (" + std::string(d >= 0 ? "+" : "") + fixed(d / fromMs * 100.0, 0) + "%)";
    return text;
}

std::string summaryLine(BootRun const& r) {
    return "boot " + formatSeconds(r.totalMs) + " = before SmoothBoot " + formatSeconds(r.processToLoadMs)
         + " + game init " + formatSeconds(r.loadToInitMs) + " + _InitComplete " + formatSeconds(r.initCompleteMs)
         + " | enabling " + std::to_string(r.modCount) + " mods " + formatSeconds(r.enableMs) + " | thread pauses "
         + std::to_string(r.pauserCount) + "x " + formatSeconds(r.pauserMs) + " (avg " + fixed(r.avgThreads, 0)
         + " threads) | fastThreadPauser=" + (r.fastPauser ? "on" : "off");
}

std::string comparisonLine(char const* label, BootRun const& base, BootRun const& run) {
    return std::string("vs ") + label + " (" + base.timestamp + ", fastThreadPauser=" + (base.fastPauser ? "on" : "off")
         + ", " + std::to_string(base.modCount) + " mods): boot " + formatSeconds(base.totalMs) + " -> " + formatSeconds(run.totalMs) + " "
         + formatDelta(base.totalMs, run.totalMs) + ", mod enabling " + formatSeconds(base.enableMs) + " -> "
         + formatSeconds(run.enableMs) + " " + formatDelta(base.enableMs, run.enableMs);
}

} // namespace sb
