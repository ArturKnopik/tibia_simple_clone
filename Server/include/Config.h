#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace g2d {

// Item given to a character that has no saved inventory yet.
struct StarterItem
{
	uint16_t id = 0;
	uint16_t count = 1;
};

// Names (Data/assets.json) of the magic effects the engine shows for its own events. An empty or unknown name
// shows nothing.
struct EngineEffects
{
	std::string login = "teleport";      // a player enters the world
	std::string logout = "puff";         // a player leaves
	std::string teleportFrom = "puff";   // a creature disappears through a teleport
	std::string teleportTo = "teleport"; // ... and appears at the destination
	std::string hit = "blood";           // a hit that did damage
	std::string block = "block";         // a missed or blocked hit
	std::string death = "puff";          // a creature died
	std::string levelUp = "hearts";      // a player advanced a level
};

// Server settings, read from a Lua file (Server/config/config.lua): plain global assignments.
struct ServerConfig
{
	std::string bindAddress = "127.0.0.1";
	uint16_t port = 7171;
	std::string accountsFile = "Data/accounts.txt";
	std::string playersDirectory = "Data/players";
	std::string itemsFile = "Data/items.json";   // item appearance (asset)
	std::string assetsFile = "Data/assets.json"; // outfits, effects, missiles (asset)
	std::string map = "Maps/world.json";         // the whole world is one map
	std::string luaDirectory = "Lua";
	bool spawnMonsters = true;
	bool allowInsecureRemote = false; // accept non-loopback clients without TLS
	int playerStepMilliseconds = 300;
	int idleTimeoutSeconds = 120;
	int maxPlayers = 500;
	int maxLoginAttempts = 3;
	std::vector<StarterItem> starterItems;
	int chunkUnloadDelaySeconds = 60; // a chunk away from every player is freed after this time (permanent ones never)
	int monsterLeashDistance = 50;    // a monster further than this from its spawn is teleported back to it
	EngineEffects effects;

	std::filesystem::path root; // data root all relative paths are resolved against
	std::filesystem::path resolve(const std::string& relativePath) const { return root / relativePath; }

	bool load(const std::filesystem::path& file, std::string& error);
};

} // namespace g2d
