#pragma once

#include "core/BootReport.hpp"
#include "core/Config.hpp"

#include <functional>
#include <string>
#include <vector>

namespace sb::hooks {

struct InstallResult {
    bool        pauser       = false; // GlobalThreadPauser constructor/destructor hooks
    bool        modEnable    = false; // ll::mod::Mod::onEnable hook (per-mod timing)
    bool        initComplete = false; // MinecraftGame::_InitComplete hook (phase timing)
    bool        fastAllowed  = false; // fast pauser can be used (ntdll export + loader version)
    std::string fastReason;           // why it is not allowed
};

struct BootResult {
    BootRun                      run;
    std::vector<ModEnableRecord> mods;
    bool                         perModTiming = false;
};

// Called once from the mod's load(). `onBootFinished` runs on the main thread when
// MinecraftGame::_InitComplete returns for the first time.
InstallResult install(Config const& config, std::function<void(BootResult const&)> onBootFinished);

// Removes every hook and waits for detours that are still running.
void uninstall();

// Turns the fast pauser off for the rest of the session (used by disable()).
void disableFastPauser();

} // namespace sb::hooks
