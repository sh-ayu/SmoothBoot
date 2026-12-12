#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sb::probe {

struct ModuleLoad {
    std::wstring name;
    std::wstring path;
    double       offsetMs = 0; // LDR_DATA_TABLE_ENTRY::LoadTime - process creation time
};

struct ThreadInfo {
    std::uint32_t id        = 0;
    double        createdMs = 0; // after process creation
    double        cpuMs     = 0; // user + kernel
};

// Snapshot of what happened in this process before SmoothBoot's load() ran.
struct StartupSnapshot {
    double                  nowMs             = 0; // process age when the snapshot was taken
    double                  processCpuMs      = 0; // all threads, user + kernel
    bool                    moduleTimesValid  = false;
    std::string             moduleTimesReason; // why module times are unavailable
    std::vector<ModuleLoad> modules;           // sorted by offsetMs
    std::vector<ThreadInfo> threads;           // sorted by createdMs
};

StartupSnapshot capture();

} // namespace sb::probe
