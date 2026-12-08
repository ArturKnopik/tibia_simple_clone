#include "Config.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace g2d {

bool ServerConfig::load(const std::filesystem::path& file, std::string& error) {
    std::ifstream in(file);
    if (!in) {
        error = "config not found: " + file.string();
        return false;
    }
    auto j = nlohmann::json::parse(in, nullptr, false, true);
    if (j.is_discarded() || !j.is_object()) {
        error = "invalid config JSON";
        return false;
    }
    try {
        bindAddress = j.value("bindAddress", bindAddress);
        port = j.value("port", port);
        accountsFile = j.value("accountsFile", accountsFile);
        playersDir = j.value("playersDir", playersDir);
        itemsFile = j.value("itemsFile", itemsFile);
        maps = j.value("maps", maps);
        startMap = j.value("startMap", startMap);
        luaDir = j.value("luaDir", luaDir);
        monstersFile = j.value("monstersFile", monstersFile);
        spawnsFile = j.value("spawnsFile", spawnsFile);
        spawnMonsters = j.value("spawnMonsters", spawnMonsters);
        allowPlainPasswords = j.value("allowPlainPasswords", allowPlainPasswords);
        allowInsecureRemote = j.value("allowInsecureRemote", allowInsecureRemote);
        playerStepMs = std::clamp(j.value("playerStepMs", playerStepMs), 50, 2000);
        idleTimeoutSec = std::max(5, j.value("idleTimeoutSec", idleTimeoutSec));
        maxPlayers = std::max(1, j.value("maxPlayers", maxPlayers));
        maxLoginAttempts = std::max(1, j.value("maxLoginAttempts", maxLoginAttempts));
    } catch (const std::exception& e) {
        error = std::string("config: ") + e.what();
        return false;
    }
    return true;
}

}  // namespace g2d
