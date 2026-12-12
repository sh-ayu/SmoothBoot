#include "core/Config.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

namespace sb {
namespace {
using Json = nlohmann::json;

void readBool(Json const& j, char const* key, bool& out, std::vector<std::string>& warnings) {
    auto it = j.find(key);
    if (it == j.end()) return;
    if (it->is_boolean()) {
        out = it->get<bool>();
    } else {
        warnings.push_back(std::string(key) + " must be true or false; using the default");
    }
}

void readInt(Json const& j, char const* key, int& out, int lo, int hi, std::vector<std::string>& warnings) {
    auto it = j.find(key);
    if (it == j.end()) return;
    if (!it->is_number_integer()) {
        warnings.push_back(std::string(key) + " must be an integer; using the default");
        return;
    }
    auto v = it->get<long long>();
    if (v < lo || v > hi) {
        warnings.push_back(
            std::string(key) + " must be between " + std::to_string(lo) + " and " + std::to_string(hi)
            + "; clamped"
        );
    }
    out = static_cast<int>(std::clamp<long long>(v, lo, hi));
}
} // namespace

ConfigParseResult parseConfig(std::string const& text) {
    ConfigParseResult result;
    Json              j = Json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        result.valid = false;
        result.warnings.push_back("config.json is not a JSON object; using defaults");
        return result;
    }
    auto& c = result.config;
    readInt(j, "version", c.version, 1, 1000, result.warnings);
    readBool(j, "fastThreadPauser", c.fastThreadPauser, result.warnings);
    readBool(j, "measure", c.measure, result.warnings);
    readInt(j, "historyLimit", c.historyLimit, 1, 10000, result.warnings);
    readInt(j, "logSlowestMods", c.logSlowestMods, 0, 100, result.warnings);
    return result;
}

std::string defaultConfigText() {
    Config const c;
    Json         j = {
        {"version",          c.version         },
        {"fastThreadPauser", c.fastThreadPauser},
        {"measure",          c.measure         },
        {"historyLimit",     c.historyLimit    },
        {"logSlowestMods",   c.logSlowestMods  },
    };
    return j.dump(4) + "\n";
}

} // namespace sb
