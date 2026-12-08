#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace g2d {

struct ServerConfig {
    std::string bindAddress = "127.0.0.1";
    uint16_t port = 7171;
    std::string accountsFile = "Data/accounts.txt";
    std::string playersDir = "Data/players";
    std::string itemsFile = "Data/items.json";
    std::vector<std::string> maps = {"Maps/town.json", "Maps/forest.json"};
    std::string startMap = "town";
    std::string luaDir = "Lua";
    std::string monstersFile = "Data/monsters.json";
    std::string spawnsFile = "Data/spawns.json";
    bool spawnMonsters = true;
    bool allowPlainPasswords = false;  // DEV ONLY: accept "plain:<password>" entries in accounts.txt
    bool allowInsecureRemote = false;  // accept non-loopback clients without TLS
    int playerStepMs = 300;
    int idleTimeoutSec = 120;
    int maxPlayers = 500;
    int maxLoginAttempts = 3;

    std::filesystem::path root;  // data root all relative paths are resolved against
    std::filesystem::path resolve(const std::string& rel) const { return root / rel; }

    bool load(const std::filesystem::path& file, std::string& error);
};

}  // namespace g2d
