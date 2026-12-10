#include "Config.h"

#define SOL_ALL_SAFETIES_ON 1
#define SOL_LUAJIT 1
#include <algorithm>
#include <sol/sol.hpp>

namespace g2d {

namespace {

template <class T>
T number(const sol::state& lua, const char* key, T fallback, T minimum, T maximum)
{
	const sol::optional<double> value = lua[key];
	return value ? T(std::clamp(*value, double(minimum), double(maximum))) : fallback;
}

std::string text(const sol::state& lua, const char* key, const std::string& fallback)
{
	const sol::optional<std::string> value = lua[key];
	return value ? *value : fallback;
}

bool flag(const sol::state& lua, const char* key, bool fallback)
{
	const sol::optional<bool> value = lua[key];
	return value ? *value : fallback;
}

void readEffects(const sol::state& lua, EngineEffects& effects)
{
	const sol::optional<sol::table> table = lua["effects"];
	if (!table) {
		return;
	}
	const auto read = [&](const char* key, std::string& out) { out = table->get_or<std::string>(key, out); };
	read("login", effects.login);
	read("logout", effects.logout);
	read("teleportFrom", effects.teleportFrom);
	read("teleportTo", effects.teleportTo);
	read("hit", effects.hit);
	read("block", effects.block);
	read("death", effects.death);
	read("levelUp", effects.levelUp);
}

void readStarterItems(const sol::state& lua, std::vector<StarterItem>& items)
{
	const sol::optional<sol::table> table = lua["starterItems"];
	if (!table) {
		return;
	}
	items.clear();
	for (const auto& [key, value] : *table) {
		const sol::table entry = value.as<sol::table>();
		const int id = entry.get_or("id", 0), count = entry.get_or("count", 1);
		if (id <= 0 || id > 0xFFFF) {
			throw std::runtime_error("starterItems: invalid item id");
		}
		items.push_back({uint16_t(id), uint16_t(std::clamp(count, 1, 0xFFFF))});
	}
}

} // namespace

bool ServerConfig::load(const std::filesystem::path& file, std::string& error)
{
	sol::state lua; // no libraries: the config only assigns values
	const sol::protected_function_result result =
	    lua.safe_script_file(file.string(), sol::script_pass_on_error, sol::load_mode::text);
	if (!result.valid()) {
		const sol::error luaError = result;
		error = "config " + file.string() + ": " + luaError.what();
		return false;
	}
	try {
		bindAddress = text(lua, "bindAddress", bindAddress);
		port = number<uint16_t>(lua, "port", port, 0, 65535);
		accountsFile = text(lua, "accountsFile", accountsFile);
		playersDirectory = text(lua, "playersDirectory", playersDirectory);
		itemsFile = text(lua, "itemsFile", itemsFile);
		assetsFile = text(lua, "assetsFile", assetsFile);
		map = text(lua, "map", map);
		luaDirectory = text(lua, "luaDirectory", luaDirectory);
		spawnMonsters = flag(lua, "spawnMonsters", spawnMonsters);
		allowInsecureRemote = flag(lua, "allowInsecureRemote", allowInsecureRemote);
		playerStepMilliseconds = number(lua, "playerStepMilliseconds", playerStepMilliseconds, 50, 2000);
		idleTimeoutSeconds = number(lua, "idleTimeoutSeconds", idleTimeoutSeconds, 5, 86400);
		maxPlayers = number(lua, "maxPlayers", maxPlayers, 1, 100000);
		maxLoginAttempts = number(lua, "maxLoginAttempts", maxLoginAttempts, 1, 100);
		chunkUnloadDelaySeconds = number(lua, "chunkUnloadDelaySeconds", chunkUnloadDelaySeconds, 1, 86400);
		monsterLeashDistance = number(lua, "monsterLeashDistance", monsterLeashDistance, 1, 1000);
		readStarterItems(lua, starterItems);
		readEffects(lua, effects);
	} catch (const std::exception& exception) {
		error = "config " + file.string() + ": " + exception.what();
		return false;
	}
	return true;
}

} // namespace g2d
