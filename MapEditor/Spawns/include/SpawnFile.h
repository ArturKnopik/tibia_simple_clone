#pragma once
#include "Core/Position.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace g2d {

// One Spawn{...} call of Lua/world/spawns.lua as the editor sees it.
struct MonsterSpawn
{
	struct Monster
	{
		std::string name;
		int count = 1;
		bool operator==(const Monster&) const = default;
	};
	Position center;
	int radius = 3;
	int respawnSeconds = 30;
	std::vector<Monster> monsters;
	// The "--" lines written directly above the call (no blank line in between), kept as they are.
	std::vector<std::string> comment;
	bool operator==(const MonsterSpawn&) const = default;

	bool contains(const Position& position) const;
};

// The monster spawns file (Lua/world/spawns.lua). Reading runs the file in a small Lua state whose only
// extra global is a Spawn function that collects its tables, so the editor sees exactly what the server sees
// (same defaults and limits). Saving writes every spawn back in the canonical format, each with its comment,
// after the text in front of the first spawn (the file header). UI-independent (unit-tested).
class SpawnFile
{
public:
	// Same limits as the server applies when it registers a spawn.
	static constexpr int MAX_RADIUS = 15;
	static constexpr int MIN_RESPAWN_SECONDS = 1;
	static constexpr int MAX_RESPAWN_SECONDS = 86400;
	static constexpr int MAX_MONSTER_COUNT = 50;

	std::vector<MonsterSpawn> spawns;
	std::string header; // everything in front of the first spawn and its comment
	std::filesystem::path path;
	bool dirty = false;
	// Monster type names (Lua/monsters); when not empty, saving refuses spawns with other names.
	std::vector<std::string> monsterNames;

	bool load(const std::filesystem::path& file, std::string& error);
	bool parse(const std::string& text, std::string& error);
	std::string serialize() const;
	// Checks the spawns, writes them and reads the written text back; on any problem the file stays untouched.
	bool save(const std::filesystem::path& file, std::string& error);
	// Problems that would make the server reject the file.
	std::vector<std::string> validate() const;

	// Editing; every change marks the file dirty. Values are clamped to the server limits.
	size_t addSpawn(const Position& center, int radius = 3, int respawnSeconds = 30);
	bool removeSpawn(size_t spawnIndex);
	bool setCenter(size_t spawnIndex, const Position& center);
	bool setRadius(size_t spawnIndex, int radius);
	bool setRespawn(size_t spawnIndex, int respawnSeconds);
	bool setComment(size_t spawnIndex, const std::string& text); // lines without "--" get a "-- " prefix
	// Adds a monster type; false when the spawn already has it (change its count instead).
	bool addMonster(size_t spawnIndex, const std::string& name, int count);
	bool setMonsterCount(size_t spawnIndex, size_t monsterIndex, int count);
	bool removeMonster(size_t spawnIndex, size_t monsterIndex);

	// The spawn whose area contains the position, nearest centre first.
	std::optional<size_t> spawnAt(const Position& position) const;

private:
	bool m_crlf = false;
};

// Names of the monster types registered by MonsterType("Name") in the .lua files of a directory, sorted.
std::vector<std::string> findMonsterNames(const std::filesystem::path& monstersDirectory);

} // namespace g2d
