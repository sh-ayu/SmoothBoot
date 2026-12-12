#pragma once

#include <string>
#include <vector>

namespace sb {

struct Config {
    int  version          = 1;
    // Replaces LeviLamina's system-wide thread snapshot with an in-process
    // enumeration while mods are being enabled at startup. Off by default.
    bool fastThreadPauser = false;
    // Records boot timings to data/boot_history.csv and the log.
    bool measure          = true;
    int  historyLimit     = 200;
    int  logSlowestMods   = 5;
};

struct ConfigParseResult {
    Config                   config;
    std::vector<std::string> warnings;
    bool                     valid = true;
};

// Missing keys keep their defaults; a field with the wrong type keeps its default and adds a warning.
ConfigParseResult parseConfig(std::string const& text);
std::string       defaultConfigText();

} // namespace sb
