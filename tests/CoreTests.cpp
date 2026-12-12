#include "core/BootReport.hpp"
#include "core/Config.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace {
int gFailures = 0;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                               \
            ++gFailures;                                                                                               \
        }                                                                                                              \
    } while (0)

bool near(double a, double b) { return std::fabs(a - b) < 0.05; }

void testConfigDefaultsAndOldFiles() {
    auto empty = sb::parseConfig("{}");
    CHECK(empty.valid);
    CHECK(empty.warnings.empty());
    CHECK(!empty.config.fastThreadPauser);
    CHECK(empty.config.measure);
    CHECK(empty.config.historyLimit == 200);

    auto partial = sb::parseConfig(R"({"version":1,"fastThreadPauser":true})");
    CHECK(partial.config.fastThreadPauser);
    CHECK(partial.config.logSlowestMods == 5);

    auto unknown = sb::parseConfig(R"({"futureKey":42,"measure":false})");
    CHECK(unknown.warnings.empty());
    CHECK(!unknown.config.measure);
}

void testConfigBadValues() {
    auto bad = sb::parseConfig(R"({"fastThreadPauser":"yes","historyLimit":0,"logSlowestMods":1.5})");
    CHECK(!bad.config.fastThreadPauser);
    CHECK(bad.config.historyLimit == 1);
    CHECK(bad.config.logSlowestMods == 5);
    CHECK(bad.warnings.size() == 3);

    auto broken = sb::parseConfig("{not json");
    CHECK(!broken.valid);
    CHECK(!broken.config.fastThreadPauser);

    auto roundTrip = sb::parseConfig(sb::defaultConfigText());
    CHECK(roundTrip.valid && roundTrip.warnings.empty());
}

void testCsvRoundTrip() {
    sb::BootRun r;
    r.timestamp       = "2026-12-12 10:00:00";
    r.fastPauser      = true;
    r.modCount        = 34;
    r.totalMs         = 15820.44;
    r.processToLoadMs = 310;
    r.loadToInitMs    = 4390;
    r.enableMs        = 10330;
    r.initCompleteMs  = 11000;
    r.pauserCount     = 231;
    r.pauserMs        = 9870;
    r.pauserHoldMs    = 9990;
    r.avgThreads      = 152.4;
    auto row          = sb::toCsvRow(r);
    auto back         = sb::parseCsvRow(row);
    CHECK(back.has_value());
    CHECK(back->timestamp == r.timestamp);
    CHECK(back->fastPauser);
    CHECK(back->modCount == 34);
    CHECK(near(back->totalMs, 15820.4));
    CHECK(back->pauserCount == 231);
    CHECK(near(back->avgThreads, 152.4));

    CHECK(!sb::parseCsvRow(sb::csvHeader()).has_value());
    CHECK(!sb::parseCsvRow("garbage").has_value());
    CHECK(!sb::parseCsvRow("t,2,34,1,1,1,1,1,1,1,1,1,1").has_value());
}

void testModRowsQuoteNames() {
    sb::ModEnableRecord m{"Weird, \"Mod\"", 12.34, 3, 4.5, false};
    CHECK(sb::toModCsvRow(m) == "\"Weird, \"\"Mod\"\"\",12.3,3,4.5,0");
}

void testBaselineAndSlowest() {
    std::vector<sb::BootRun> h(4);
    h[0].modCount = 34, h[0].fastPauser = false, h[0].timestamp = "a";
    h[1].modCount = 34, h[1].fastPauser = true, h[1].timestamp = "b";
    h[2].modCount = 33, h[2].fastPauser = false, h[2].timestamp = "c";
    h[3].modCount = 34, h[3].fastPauser = false, h[3].timestamp = "d";
    CHECK(sb::findBaseline(h, 34, false)->timestamp == "d");
    CHECK(sb::findBaseline(h, 34, true)->timestamp == "b");
    CHECK(sb::findBaseline(h, 10, false)->timestamp == "d");
    CHECK(sb::findBaseline(h, 33, false)->timestamp == "c");
    CHECK(!sb::findBaseline({}, 34, false).has_value());

    std::vector<sb::ModEnableRecord> mods{{"a", 5}, {"b", 50}, {"c", 20}};
    auto                             top = sb::slowestMods(mods, 2);
    CHECK(top.size() == 2 && top[0].name == "b" && top[1].name == "c");
}

void testTrimAndFormat() {
    std::vector<std::string> lines{"h", "1", "2", "3", "4"};
    auto                     t = sb::trimHistory(lines, 2);
    CHECK(t.size() == 3 && t[0] == "h" && t[1] == "3" && t[2] == "4");
    CHECK(sb::trimHistory(lines, 10).size() == 5);
    CHECK(sb::formatSeconds(10330) == "10.33s");
    CHECK(sb::formatDelta(10000, 2000) == "-8.00s (-80%)");
    CHECK(sb::formatDelta(0, 500) == "+0.50s");
}
} // namespace

int main() {
    testConfigDefaultsAndOldFiles();
    testConfigBadValues();
    testCsvRoundTrip();
    testModRowsQuoteNames();
    testBaselineAndSlowest();
    testTrimAndFormat();
    if (gFailures == 0) std::printf("all SmoothBoot core tests passed\n");
    return gFailures == 0 ? 0 : 1;
}
