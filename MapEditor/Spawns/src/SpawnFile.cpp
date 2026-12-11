// Reads, edits and writes the monster spawns file (Lua/world/spawns.lua).
//
// Reading runs the file in a small Lua state instead of parsing the text: the editor then accepts anything the
// server accepts (any formatting, comments anywhere, computed values) and applies the same defaults and limits.
// The Lua state reports the line of every Spawn call, which is enough to find the comment written above it and
// the file header in front of the first spawn. Saving writes the spawns in one canonical format and reads the
// written text back before replacing the file, so a file the editor cannot reproduce is never overwritten.
#include "SpawnFile.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace g2d {

namespace {

constexpr int DEFAULT_RADIUS = 3;
constexpr int DEFAULT_RESPAWN_SECONDS = 30;
constexpr const char* MONSTER_INDENT = "    ";

std::vector<std::string> splitLines(const std::string& text)
{
	std::vector<std::string> lines;
	std::istringstream stream(text);
	std::string line;
	while (std::getline(stream, line)) {
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		lines.push_back(std::move(line));
	}
	return lines;
}

std::string trimmed(const std::string& text)
{
	const size_t first = text.find_first_not_of(" \t");
	if (first == std::string::npos) {
		return "";
	}
	const size_t last = text.find_last_not_of(" \t");
	return text.substr(first, last - first + 1);
}

bool isCommentLine(const std::string& line) { return trimmed(line).starts_with("--"); }

std::string luaString(const std::string& text)
{
	std::string quoted = "\"";
	for (const char character : text) {
		switch (character) {
			case '\\':
				quoted += "\\\\";
				break;
			case '"':
				quoted += "\\\"";
				break;
			case '\n':
				quoted += "\\n";
				break;
			case '\r':
				quoted += "\\r";
				break;
			default:
				if (static_cast<unsigned char>(character) < 0x20) {
					quoted += std::format("\\{}", int(static_cast<unsigned char>(character)));
				} else {
					quoted += character;
				}
		}
	}
	return quoted + "\"";
}

// Same rules as the server's registration of a spawn (Server/src/ScriptEngine.cpp).
MonsterSpawn spawnFromLua(const sol::table& definition)
{
	MonsterSpawn spawn;
	const sol::optional<sol::table> center = definition["center"];
	if (!center) {
		throw std::runtime_error("spawn without center");
	}
	const int x = center->get_or("x", -1), y = center->get_or("y", -1), z = center->get_or("z", -1);
	if (x < 0 || y < 0 || z < 0 || x > MAX_COORDINATE || y > MAX_COORDINATE || z > MAX_Z) {
		throw std::runtime_error("invalid position table");
	}
	spawn.center = {uint16_t(x), uint16_t(y), uint8_t(z)};
	spawn.radius = std::clamp(definition.get_or("radius", DEFAULT_RADIUS), 0, SpawnFile::MAX_RADIUS);
	spawn.respawnSeconds = std::clamp(definition.get_or("respawn", DEFAULT_RESPAWN_SECONDS),
	                                  SpawnFile::MIN_RESPAWN_SECONDS, SpawnFile::MAX_RESPAWN_SECONDS);
	const sol::optional<sol::table> monsters = definition["monsters"];
	if (!monsters) {
		throw std::runtime_error("spawn without monsters");
	}
	for (const auto& [key, value] : *monsters) {
		if (value.get_type() != sol::type::table) {
			throw std::runtime_error("spawn: a monster entry is not a table");
		}
		const sol::table entry = value.as<sol::table>();
		const sol::optional<std::string> name = entry["name"];
		if (!name) {
			throw std::runtime_error("spawn: a monster entry without name");
		}
		spawn.monsters.push_back({*name, std::clamp(entry.get_or("count", 1), 0, SpawnFile::MAX_MONSTER_COUNT)});
	}
	return spawn;
}

struct CollectedSpawn
{
	MonsterSpawn spawn;
	int line = 0; // line of the Spawn call, 1-based (0 = unknown)
};

bool runSpawnScript(const std::string& text, std::vector<CollectedSpawn>& collected, std::string& error)
{
	sol::state lua;
	lua.open_libraries(sol::lib::base, sol::lib::string, sol::lib::table, sol::lib::math);
	lua["dofile"] = sol::lua_nil;
	lua["loadfile"] = sol::lua_nil;
	lua["require"] = sol::lua_nil;
	lua.set_function("Spawn", [&collected](sol::table definition, sol::this_state state) {
		lua_Debug callInfo{};
		int line = 0;
		if (lua_getstack(state, 1, &callInfo) && lua_getinfo(state, "l", &callInfo)) {
			line = callInfo.currentline;
		}
		collected.push_back({spawnFromLua(definition), line});
	});
	auto result = lua.safe_script(text, sol::script_pass_on_error, "spawns.lua", sol::load_mode::text);
	if (!result.valid()) {
		const sol::error luaError = result;
		error = luaError.what();
		return false;
	}
	return true;
}

std::string joinLines(const std::vector<std::string>& lines, size_t begin, size_t end)
{
	std::string joined;
	for (size_t i = begin; i < end; ++i) {
		joined += lines[i];
		joined += '\n';
	}
	return joined;
}

} // namespace

bool MonsterSpawn::contains(const Position& position) const
{
	return position.z == center.z && std::abs(int(position.x) - int(center.x)) <= radius &&
	       std::abs(int(position.y) - int(center.y)) <= radius;
}

// ------------------------------------------------------------------ reading

bool SpawnFile::load(const std::filesystem::path& file, std::string& error)
{
	std::ifstream stream(file, std::ios::binary);
	if (!stream) {
		error = "cannot open " + file.string();
		return false;
	}
	std::ostringstream content;
	content << stream.rdbuf();
	if (!parse(content.str(), error)) {
		error = file.filename().string() + ": " + error;
		return false;
	}
	path = file;
	return true;
}

bool SpawnFile::parse(const std::string& text, std::string& error)
{
	std::vector<CollectedSpawn> collected;
	if (!runSpawnScript(text, collected, error)) {
		return false;
	}
	const std::vector<std::string> lines = splitLines(text);
	size_t headerEnd = lines.size();
	std::vector<MonsterSpawn> loaded;
	for (CollectedSpawn& entry : collected) {
		if (entry.line >= 1 && size_t(entry.line) <= lines.size()) {
			size_t commentStart = size_t(entry.line) - 1;
			while (commentStart > 0 && isCommentLine(lines[commentStart - 1])) {
				--commentStart;
			}
			for (size_t i = commentStart; i + 1 < size_t(entry.line); ++i) {
				entry.spawn.comment.push_back(lines[i]);
			}
			headerEnd = std::min(headerEnd, commentStart);
		}
		loaded.push_back(std::move(entry.spawn));
	}
	while (headerEnd > 0 && trimmed(lines[headerEnd - 1]).empty()) {
		--headerEnd;
	}
	header = joinLines(lines, 0, headerEnd);
	spawns = std::move(loaded);
	m_crlf = text.find("\r\n") != std::string::npos;
	dirty = false;
	return true;
}

// ------------------------------------------------------------------ writing

std::string SpawnFile::serialize() const
{
	std::string text = header;
	for (const MonsterSpawn& spawn : spawns) {
		if (!text.empty()) {
			text += '\n';
		}
		for (const std::string& line : spawn.comment) {
			text += line + '\n';
		}
		text += std::format("Spawn{{center = {{x = {}, y = {}, z = {}}}, radius = {}, respawn = {}, monsters = {{\n",
		                    spawn.center.x, spawn.center.y, int(spawn.center.z), spawn.radius, spawn.respawnSeconds);
		for (const MonsterSpawn::Monster& monster : spawn.monsters) {
			text +=
			    std::format("{}{{name = {}, count = {}}},\n", MONSTER_INDENT, luaString(monster.name), monster.count);
		}
		text += "}}\n";
	}
	if (!m_crlf) {
		return text;
	}
	std::string windowsText;
	for (const char character : text) {
		if (character == '\n') {
			windowsText += '\r';
		}
		windowsText += character;
	}
	return windowsText;
}

std::vector<std::string> SpawnFile::validate() const
{
	std::vector<std::string> problems;
	const std::set<std::string> known(monsterNames.begin(), monsterNames.end());
	for (const MonsterSpawn& spawn : spawns) {
		if (spawn.monsters.empty()) {
			problems.push_back("Spawn " + spawn.center.str() + " has no monsters");
		}
		for (const MonsterSpawn::Monster& monster : spawn.monsters) {
			if (monster.name.empty()) {
				problems.push_back("Spawn " + spawn.center.str() + " has a monster without a name");
			} else if (!known.empty() && !known.contains(monster.name)) {
				problems.push_back("Spawn " + spawn.center.str() + ": unknown monster '" + monster.name + "'");
			}
		}
	}
	return problems;
}

bool SpawnFile::save(const std::filesystem::path& file, std::string& error)
{
	const std::vector<std::string> problems = validate();
	if (!problems.empty()) {
		error = problems.front() + (problems.size() > 1 ? std::format(" (and {} more)", problems.size() - 1) : "");
		return false;
	}
	const std::string text = serialize();
	SpawnFile readBack;
	if (!readBack.parse(text, error)) {
		error = "the written text does not run: " + error;
		return false;
	}
	if (readBack.spawns != spawns || readBack.header != header) {
		error = "the written text would not read back the same (the file header holds code the editor cannot keep)";
		return false;
	}
	std::filesystem::path temporary = file;
	temporary += ".tmp";
	{
		std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
		if (!stream || !stream.write(text.data(), std::streamsize(text.size()))) {
			error = "cannot write " + temporary.string();
			return false;
		}
	}
	std::error_code errorCode;
	std::filesystem::rename(temporary, file, errorCode);
	if (errorCode) {
		std::filesystem::remove(temporary, errorCode);
		error = "cannot replace " + file.string();
		return false;
	}
	path = file;
	dirty = false;
	return true;
}

// ------------------------------------------------------------------ editing

size_t SpawnFile::addSpawn(const Position& center, int radius, int respawnSeconds)
{
	MonsterSpawn spawn;
	spawn.center = center;
	spawn.radius = std::clamp(radius, 0, MAX_RADIUS);
	spawn.respawnSeconds = std::clamp(respawnSeconds, MIN_RESPAWN_SECONDS, MAX_RESPAWN_SECONDS);
	spawns.push_back(std::move(spawn));
	dirty = true;
	return spawns.size() - 1;
}

bool SpawnFile::removeSpawn(size_t spawnIndex)
{
	if (spawnIndex >= spawns.size()) {
		return false;
	}
	spawns.erase(spawns.begin() + std::ptrdiff_t(spawnIndex));
	dirty = true;
	return true;
}

bool SpawnFile::setCenter(size_t spawnIndex, const Position& center)
{
	if (spawnIndex >= spawns.size() || spawns[spawnIndex].center == center || center.z > MAX_Z) {
		return false;
	}
	spawns[spawnIndex].center = center;
	dirty = true;
	return true;
}

bool SpawnFile::setRadius(size_t spawnIndex, int radius)
{
	radius = std::clamp(radius, 0, MAX_RADIUS);
	if (spawnIndex >= spawns.size() || spawns[spawnIndex].radius == radius) {
		return false;
	}
	spawns[spawnIndex].radius = radius;
	dirty = true;
	return true;
}

bool SpawnFile::setRespawn(size_t spawnIndex, int respawnSeconds)
{
	respawnSeconds = std::clamp(respawnSeconds, MIN_RESPAWN_SECONDS, MAX_RESPAWN_SECONDS);
	if (spawnIndex >= spawns.size() || spawns[spawnIndex].respawnSeconds == respawnSeconds) {
		return false;
	}
	spawns[spawnIndex].respawnSeconds = respawnSeconds;
	dirty = true;
	return true;
}

bool SpawnFile::setComment(size_t spawnIndex, const std::string& text)
{
	if (spawnIndex >= spawns.size()) {
		return false;
	}
	std::vector<std::string> comment;
	for (const std::string& line : splitLines(text)) {
		if (trimmed(line).empty()) {
			continue; // a blank line would detach the comment from its spawn
		}
		comment.push_back(isCommentLine(line) ? line : "-- " + line);
	}
	if (spawns[spawnIndex].comment == comment) {
		return false;
	}
	spawns[spawnIndex].comment = std::move(comment);
	dirty = true;
	return true;
}

bool SpawnFile::addMonster(size_t spawnIndex, const std::string& name, int count)
{
	if (spawnIndex >= spawns.size() || name.empty()) {
		return false;
	}
	auto& monsters = spawns[spawnIndex].monsters;
	if (std::any_of(monsters.begin(), monsters.end(),
	                [&](const MonsterSpawn::Monster& monster) { return monster.name == name; })) {
		return false;
	}
	monsters.push_back({name, std::clamp(count, 0, MAX_MONSTER_COUNT)});
	dirty = true;
	return true;
}

bool SpawnFile::setMonsterCount(size_t spawnIndex, size_t monsterIndex, int count)
{
	if (spawnIndex >= spawns.size() || monsterIndex >= spawns[spawnIndex].monsters.size()) {
		return false;
	}
	count = std::clamp(count, 0, MAX_MONSTER_COUNT);
	MonsterSpawn::Monster& monster = spawns[spawnIndex].monsters[monsterIndex];
	if (monster.count == count) {
		return false;
	}
	monster.count = count;
	dirty = true;
	return true;
}

bool SpawnFile::removeMonster(size_t spawnIndex, size_t monsterIndex)
{
	if (spawnIndex >= spawns.size() || monsterIndex >= spawns[spawnIndex].monsters.size()) {
		return false;
	}
	auto& monsters = spawns[spawnIndex].monsters;
	monsters.erase(monsters.begin() + std::ptrdiff_t(monsterIndex));
	dirty = true;
	return true;
}

std::optional<size_t> SpawnFile::spawnAt(const Position& position) const
{
	std::optional<size_t> nearest;
	int nearestDistance = 0;
	for (size_t i = 0; i < spawns.size(); ++i) {
		if (!spawns[i].contains(position)) {
			continue;
		}
		const int distance = std::max(std::abs(int(position.x) - int(spawns[i].center.x)),
		                              std::abs(int(position.y) - int(spawns[i].center.y)));
		if (!nearest || distance < nearestDistance) {
			nearest = i;
			nearestDistance = distance;
		}
	}
	return nearest;
}

// ------------------------------------------------------------------ monster types

std::vector<std::string> findMonsterNames(const std::filesystem::path& monstersDirectory)
{
	static const std::regex registration(R"regex(MonsterType\s*\(\s*"([^"\\]*)")regex");
	std::set<std::string> names;
	std::error_code errorCode;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(monstersDirectory, errorCode)) {
		if (!entry.is_regular_file() || entry.path().extension() != ".lua") {
			continue;
		}
		std::ifstream stream(entry.path(), std::ios::binary);
		std::ostringstream content;
		content << stream.rdbuf();
		const std::string text = content.str();
		for (std::sregex_iterator match(text.begin(), text.end(), registration), end; match != end; ++match) {
			names.insert((*match)[1].str());
		}
	}
	return {names.begin(), names.end()};
}

} // namespace g2d
