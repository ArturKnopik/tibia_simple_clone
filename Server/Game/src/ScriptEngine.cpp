#define SOL_ALL_SAFETIES_ON 1
#define SOL_LUAJIT 1
#include "ScriptEngine.h"

#include "Core/Log.h"
#include "Game.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <optional>
#include <sol/sol.hpp>
#include <unordered_map>

namespace g2d {

using Clock = std::chrono::steady_clock;

namespace {

// Handle given to Lua instead of raw pointers: resolved on every call, safe after the creature is gone.
struct LuaCreature
{
	uint32_t id = 0;
};

constexpr const char* kCreatureEventTypes[] = {"login",        "logout",  "move",  "think",
                                               "healthchange", "advance", "death", "kill"};
constexpr const char* kGlobalEventTypes[] = {"startup", "shutdown", "think"};
constexpr const char* kCallbackTypes[] = {"onLook",         "onMoveItem",       "onEquip",     "onDeEquip",
                                          "onTargetCombat", "onGainExperience", "onTransition"};

template <size_t N>
bool isOneOf(const char* const (&names)[N], const std::string& name)
{
	return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

} // namespace

struct ScriptEngine::Impl
{
	sol::state lua; // declared first: destroyed last
	// CreatureEvent name -> event type -> handler (ordered: handlers run in name order)
	std::map<std::string, std::map<std::string, sol::protected_function>> creatureEvents;
	struct GlobalEvent
	{
		std::string name, type;
		sol::protected_function handler;
		std::chrono::milliseconds interval{0};
		Clock::time_point nextRun{};
	};
	std::vector<GlobalEvent> globalEvents;
	std::vector<std::pair<std::string, sol::protected_function>> talkActions; // words -> handler
	std::map<std::string, Spell> spells;                                      // lowercase words -> spell
	std::unordered_map<uint16_t, sol::protected_function> useByActionId, useByItemId, stepInByActionId, stepInByItemId;
	std::map<std::string, std::vector<sol::protected_function>> callbacks; // EventCallback type -> handlers
	// addEvent callbacks waiting in the game dispatcher, keyed by dispatcher task id.
	std::unordered_map<TaskDispatcher::TaskId, sol::protected_function> scheduledEvents;
	struct NpcScript
	{
		sol::protected_function think, hear;
		sol::table data;
	};
	std::unordered_map<uint32_t, NpcScript> npcs;
	Clock::time_point startTime = Clock::now();
};

namespace {

sol::table positionToLua(sol::state_view lua, const Position& position)
{
	return lua.create_table_with("x", position.x, "y", position.y, "z", position.z);
}

Position positionFromLua(const sol::table& table)
{
	const int x = table.get_or("x", -1), y = table.get_or("y", -1), z = table.get_or("z", -1);
	if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
		throw std::runtime_error("invalid position table");
	}
	return {uint16_t(x), uint16_t(y), uint8_t(z)};
}

sol::object optionalPositionToLua(sol::state_view lua, const std::optional<Position>& position)
{
	return position ? sol::object(positionToLua(lua, *position)) : sol::object(sol::lua_nil);
}

// {id, count, actionId, name} plus where the item is (position / slot / equipSlot when known).
sol::table itemToLua(sol::state_view lua, const Game& game, const Item& item,
                     const std::optional<Position>& position = std::nullopt, const ItemLocation* location = nullptr)
{
	const ItemType* type = game.items().get(item.typeId);
	sol::table table = lua.create_table_with("id", item.typeId, "count", item.count, "actionId", item.actionId, "name",
	                                         type ? type->name : std::string());
	if (position) {
		table["position"] = positionToLua(lua, *position);
	}
	if (location && location->type == ItemLocationType::Inventory) {
		table["slot"] = location->slot;
	} else if (location && location->type == ItemLocationType::Equipment) {
		table["equipSlot"] = equipSlotName(static_cast<EquipSlot>(location->slot));
	}
	return table;
}

sol::table locationToLua(sol::state_view lua, const ItemLocation& location)
{
	switch (location.type) {
		case ItemLocationType::World:
			return lua.create_table_with("type", "world", "position", positionToLua(lua, location.position));
		case ItemLocationType::Inventory:
			return lua.create_table_with("type", "inventory", "slot", location.slot);
		case ItemLocationType::Equipment:
			return lua.create_table_with("type", "equipment", "slot",
			                             equipSlotName(static_cast<EquipSlot>(location.slot)));
	}
	return lua.create_table();
}

sol::object creatureOrNil(sol::state_view lua, const Creature* creature)
{
	return creature ? sol::make_object(lua, LuaCreature{creature->id()}) : sol::object(sol::lua_nil);
}

template <class... Args>
sol::protected_function_result safeCall(const sol::protected_function& function, size_t& errors,
                                        const std::string& what, Args&&... args)
{
	sol::protected_function_result result = function(std::forward<Args>(args)...);
	if (!result.valid()) {
		sol::error error = result;
		++errors;
		log::error("Lua error in {}: {}", what, error.what());
	}
	return result;
}

bool returnedBool(const sol::protected_function_result& result, bool value)
{
	return result.valid() && result.get_type() == sol::type::boolean && result.get<bool>() == value;
}

bool isValidDirectionValue(int direction) { return direction >= 0 && direction <= 3; }

std::optional<sol::protected_function> optionalFunction(const sol::table& definition, const char* key)
{
	if (auto function = definition.get<sol::optional<sol::protected_function>>(key)) {
		return *function;
	}
	return std::nullopt;
}

// "energy-bolt" -> "ENERGY_BOLT"
std::string constantName(const std::string& name)
{
	std::string out;
	for (char character : name) {
		out.push_back(std::isalnum(static_cast<unsigned char>(character))
		                  ? char(std::toupper(static_cast<unsigned char>(character)))
		                  : '_');
	}
	return out;
}

// An asset reference given by id (number) or name (string).
template <class Lookup>
std::optional<uint16_t> assetArg(const sol::object& value, Lookup byName, const char* what)
{
	if (value.is<int>()) {
		return uint16_t(std::clamp(value.as<int>(), 0, 0xFFFF));
	}
	if (value.is<std::string>()) {
		if (auto id = byName(value.as<std::string>())) {
			return id;
		}
		throw std::runtime_error(std::string("unknown ") + what + " '" + value.as<std::string>() + "'");
	}
	return std::nullopt;
}

std::optional<uint16_t> itemArg(const Game& game, const sol::object& value)
{
	if (value.is<int>()) {
		const int id = value.as<int>();
		if (id <= 0 || id > 0xFFFF || !game.items().get(uint16_t(id))) {
			throw std::runtime_error("unknown item id " + std::to_string(id));
		}
		return uint16_t(id);
	}
	if (value.is<std::string>()) {
		if (const ItemType* type = game.items().findByName(value.as<std::string>())) {
			return type->id;
		}
		throw std::runtime_error("unknown item '" + value.as<std::string>() + "'");
	}
	return std::nullopt;
}

uint16_t countArg(const sol::optional<int>& count)
{
	return uint16_t(std::clamp(count.value_or(1), 1, int(UINT16_MAX)));
}

// print() replacement that writes to the server log.
void luaPrint(sol::variadic_args arguments, sol::this_state luaState)
{
	sol::state_view lua(luaState);
	sol::protected_function tostring = lua["tostring"];
	std::string line;
	for (auto argument : arguments) {
		if (!line.empty()) {
			line += "\t";
		}
		sol::object object = argument;
		auto text = tostring(object);
		line += text.valid() ? text.get<std::string>() : "?";
	}
	log::info("[lua] {}", line);
}

// ------------------------------------------------------------------ definitions registered by scripts

MonsterType parseMonsterType(const sol::table& definition, const Game& game)
{
	MonsterType monsterType;
	monsterType.name = definition.get<std::string>("name").substr(0, 32);
	const auto outfitByName = [&](const std::string& outfitName) { return game.assets().outfitId(outfitName); };
	if (auto outfit = assetArg(definition["outfit"], outfitByName, "outfit")) {
		monsterType.outfit = *outfit;
	}
	monsterType.health = std::max(1, definition.get_or("health", monsterType.health));
	monsterType.stepMilliseconds =
	    std::clamp(definition.get_or("stepMilliseconds", monsterType.stepMilliseconds), 100, 5000);
	monsterType.armor = std::max(0, definition.get_or("armor", monsterType.armor));
	monsterType.defense = std::clamp(definition.get_or("defense", monsterType.defense), 0, 90);
	monsterType.experience = std::max(0, definition.get_or("experience", monsterType.experience));
	monsterType.viewRange = std::clamp(definition.get_or("viewRange", monsterType.viewRange), 1, 8);
	monsterType.passive = definition.get_or("passive", monsterType.passive);
	if (const sol::optional<sol::table> attack = definition["attack"]) {
		monsterType.minDamage = std::max(0, attack->get_or("min", monsterType.minDamage));
		monsterType.maxDamage = std::max(monsterType.minDamage, attack->get_or("max", monsterType.maxDamage));
		monsterType.attackMilliseconds =
		    std::clamp(attack->get_or("interval", monsterType.attackMilliseconds), 200, 20000);
		monsterType.range = std::clamp(attack->get_or("range", monsterType.range), 1, 7);
		const auto missileByName = [&](const std::string& missileName) { return game.assets().missileId(missileName); };
		if (auto missile = assetArg((*attack)["missile"], missileByName, "missile")) {
			monsterType.missile = MissileId(*missile);
		}
	}
	if (auto corpse = itemArg(game, definition["corpse"])) {
		monsterType.corpse = *corpse;
	}
	if (const sol::optional<sol::table> events = definition["events"]) {
		for (const auto& [key, value] : *events) {
			monsterType.events.push_back(value.as<std::string>());
		}
	}
	return monsterType;
}

Spawn parseSpawn(const sol::table& definition, const Game& game)
{
	Spawn spawn;
	spawn.center = positionFromLua(definition.get<sol::table>("center"));
	spawn.radius = std::clamp(definition.get_or("radius", spawn.radius), 0, 15);
	spawn.respawnSeconds = std::clamp(definition.get_or("respawn", spawn.respawnSeconds), 1, 86400);
	for (const auto& [key, value] : definition.get<sol::table>("monsters")) {
		const sol::table entry = value.as<sol::table>();
		Spawn::Entry spawnEntry;
		spawnEntry.monster = entry.get<std::string>("name");
		spawnEntry.count = std::clamp(entry.get_or("count", 1), 0, 50);
		if (!game.monsterType(spawnEntry.monster)) {
			throw std::runtime_error("spawn: unknown monster '" + spawnEntry.monster + "'");
		}
		spawn.monsters.push_back(std::move(spawnEntry));
	}
	if (spawn.monsters.empty()) {
		throw std::runtime_error("spawn without monsters");
	}
	return spawn;
}

ItemAttributes parseItemAttributes(const sol::table& definition)
{
	ItemAttributes attributes;
	if (const sol::optional<std::string> slot = definition["slot"]) {
		EquipSlot parsed;
		if (!parseEquipSlot(*slot, parsed)) {
			throw std::runtime_error("unknown equipment slot '" + *slot + "'");
		}
		attributes.slot = parsed;
	}
	attributes.attack = std::clamp(definition.get_or("attack", 0), -1000, 1000);
	attributes.defense = std::clamp(definition.get_or("defense", 0), -100, 100);
	attributes.armor = std::clamp(definition.get_or("armor", 0), -1000, 1000);
	attributes.maxHealth = std::clamp(definition.get_or("maxHealth", 0), -100000, 100000);
	attributes.speed = std::clamp(definition.get_or("speed", 0), -90, 500);
	return attributes;
}

std::string lowercase(std::string text)
{
	for (char& character : text) {
		character = char(std::tolower(static_cast<unsigned char>(character)));
	}
	return text;
}

// Engine.registerSpell{words = "...", level, mana, cooldown, range, area = {{x, y}, ...}, minDamage, maxDamage,
//                     effect, missile, message}. The area defaults to the caster's own tile.
Spell parseSpell(const sol::table& definition, const Game& game)
{
	Spell spell;
	spell.words = definition.get<std::string>("words");
	if (spell.words.empty() || spell.words.size() > 64) {
		throw std::runtime_error("spell: expected 1..64 characters of words");
	}
	spell.level = std::clamp(definition.get_or("level", 1), 1, 1000);
	spell.mana = std::clamp(definition.get_or("mana", 0), 0, 100000);
	spell.cooldown = std::chrono::milliseconds(std::clamp(definition.get_or("cooldown", 1000), 0, 3600000));
	spell.range = std::clamp(definition.get_or("range", 0), 0, 7);
	spell.minDamage = std::max(0, definition.get_or("minDamage", 0));
	spell.maxDamage = std::max(spell.minDamage, definition.get_or("maxDamage", spell.minDamage));
	const std::string message = definition.get_or("message", std::string());
	spell.message = message.substr(0, 255);
	if (auto effect = assetArg(
	        definition["effect"], [&](const std::string& name) { return game.assets().effectId(name); }, "effect")) {
		spell.effect = static_cast<EffectId>(*effect);
	}
	if (auto missile = assetArg(
	        definition["missile"], [&](const std::string& name) { return game.assets().missileId(name); }, "missile")) {
		spell.missile = static_cast<MissileId>(*missile);
	}
	if (const sol::optional<sol::table> area = definition["area"]) {
		spell.area.clear();
		for (const auto& [key, value] : *area) {
			const sol::table offset = value.as<sol::table>();
			const int x = std::clamp(offset.get_or(1, 0), -15, 15);
			const int y = std::clamp(offset.get_or(2, 0), -15, 15);
			spell.area.emplace_back(x, y);
		}
		if (spell.area.empty()) {
			throw std::runtime_error("spell: the area is empty");
		}
	}
	return spell;
}

// ------------------------------------------------------------------ Creature usertype

void addCreatureQueries(sol::usertype<LuaCreature>& luaType, Game& game)
{
	luaType["getId"] = [](LuaCreature& luaCreature) { return luaCreature.id; };
	luaType["isValid"] = [&game](LuaCreature& luaCreature) { return game.getCreature(luaCreature.id) != nullptr; };
	luaType["isPlayer"] = [&game](LuaCreature& luaCreature) {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature && creature->isPlayer();
	};
	luaType["isNpc"] = [&game](LuaCreature& luaCreature) {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature && creature->isNpc();
	};
	luaType["isMonster"] = [&game](LuaCreature& luaCreature) {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature && creature->isMonster();
	};
	luaType["getName"] = [&game](LuaCreature& luaCreature) -> sol::optional<std::string> {
		const Creature* creature = game.getCreature(luaCreature.id);
		if (!creature) {
			return sol::nullopt;
		}
		return creature->name();
	};
	luaType["getPosition"] = [&game](LuaCreature& luaCreature, sol::this_state luaState) -> sol::object {
		const Creature* creature = game.getCreature(luaCreature.id);
		if (!creature) {
			return sol::lua_nil;
		}
		return positionToLua(luaState, creature->position);
	};
	luaType["getDirection"] = [&game](LuaCreature& luaCreature) -> int {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature ? int(creature->info.direction) : -1;
	};
	luaType["getOutfit"] = [&game](LuaCreature& luaCreature) -> int {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature ? int(creature->info.outfit) : -1;
	};
	luaType["getStepMilliseconds"] = [&game](LuaCreature& luaCreature) -> int {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature ? int(creature->info.stepMilliseconds) : 0;
	};
	luaType["getTarget"] = [&game](LuaCreature& luaCreature, sol::this_state luaState) -> sol::object {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creatureOrNil(luaState,
		                     creature && creature->attackTarget ? game.getCreature(creature->attackTarget) : nullptr);
	};
}

void addCreatureStats(sol::usertype<LuaCreature>& luaType, Game& game)
{
	luaType["getHealth"] = [&game](LuaCreature& luaCreature) -> int {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature ? creature->health : 0;
	};
	luaType["getMaxHealth"] = [&game](LuaCreature& luaCreature) -> int {
		const Creature* creature = game.getCreature(luaCreature.id);
		return creature ? creature->maxHealth : 0;
	};
	luaType["addHealth"] = [&game](LuaCreature& luaCreature, int amount) {
		Creature* creature = game.getCreature(luaCreature.id);
		if (creature && amount != 0) {
			game.changeHealth(*creature, nullptr, std::clamp(amount, -100000, 100000));
		}
	};
	luaType["getLevel"] = [&game](LuaCreature& luaCreature) -> int {
		const Player* player = game.getPlayer(luaCreature.id);
		return player ? player->level : 0;
	};
	luaType["getExperience"] = [&game](LuaCreature& luaCreature) -> int64_t {
		const Player* player = game.getPlayer(luaCreature.id);
		return player ? int64_t(player->experience) : 0;
	};
	luaType["addExperience"] = [&game](LuaCreature& luaCreature, int64_t amount) {
		Player* player = game.getPlayer(luaCreature.id);
		if (player && amount > 0) {
			game.addExperience(*player, uint64_t(amount));
		}
	};
	// Totals of the worn equipment: {attack, defense, armor, maxHealth, speed}.
	luaType["getEquipmentBonus"] = [&game](LuaCreature& luaCreature, sol::this_state luaState) -> sol::object {
		const Player* player = game.getPlayer(luaCreature.id);
		if (!player) {
			return sol::lua_nil;
		}
		sol::state_view lua(luaState);
		return lua.create_table_with("attack", player->bonus.attack, "defense", player->bonus.defense, "armor",
		                             player->bonus.armor, "maxHealth", player->bonus.maxHealth, "speed",
		                             player->bonus.speed);
	};
}

void addCreatureActions(sol::usertype<LuaCreature>& luaType, Game& game)
{
	luaType["sendMessage"] = [&game](LuaCreature& luaCreature, const std::string& text, sol::optional<int> type) {
		if (Player* player = game.getPlayer(luaCreature.id)) {
			game.sendTextMessage(*player, text, static_cast<MessageType>(std::clamp(type.value_or(0), 0, 3)));
		}
	};
	luaType["say"] = [&game](LuaCreature& luaCreature, const std::string& text) {
		if (Creature* creature = game.getCreature(luaCreature.id)) {
			game.creatureSay(*creature, text.substr(0, 255));
		}
	};
	luaType["teleport"] = [&game](LuaCreature& luaCreature, sol::table position) {
		Creature* creature = game.getCreature(luaCreature.id);
		if (!creature) {
			return false;
		}
		return game.teleportCreature(*creature, positionFromLua(position));
	};
	luaType["move"] = [&game](LuaCreature& luaCreature, int direction) {
		Creature* creature = game.getCreature(luaCreature.id);
		if (!creature || !isValidDirectionValue(direction) || Clock::now() < creature->nextStepAt) {
			return false;
		}
		return game.walkCreature(*creature, static_cast<Direction>(direction));
	};
	luaType["turn"] = [&game](LuaCreature& luaCreature, int direction) {
		Creature* creature = game.getCreature(luaCreature.id);
		if (creature && isValidDirectionValue(direction)) {
			game.turnCreature(*creature, static_cast<Direction>(direction));
		}
	};
}

// creature:registerEvent(name) / unregisterEvent(name): which CreatureEvents fire for this creature.
void addCreatureEvents(sol::usertype<LuaCreature>& luaType, Game& game, ScriptEngine& engine)
{
	luaType["registerEvent"] = [&game, &engine](LuaCreature& luaCreature, const std::string& name) {
		Creature* creature = game.getCreature(luaCreature.id);
		if (!creature) {
			return false;
		}
		if (!engine.hasCreatureEvent(name)) {
			throw std::runtime_error("registerEvent: no creature event named '" + name + "'");
		}
		return creature->registerEvent(name);
	};
	luaType["unregisterEvent"] = [&game](LuaCreature& luaCreature, const std::string& name) {
		Creature* creature = game.getCreature(luaCreature.id);
		return creature && creature->unregisterEvent(name);
	};
	luaType["getEvents"] = [&game](LuaCreature& luaCreature, sol::this_state luaState) {
		sol::state_view lua(luaState);
		sol::table out = lua.create_table();
		if (const Creature* creature = game.getCreature(luaCreature.id)) {
			int i = 1;
			for (const std::string& name : creature->events) {
				out[i++] = name;
			}
		}
		return out;
	};
}

void addPlayerItems(sol::usertype<LuaCreature>& luaType, Game& game)
{
	// player:addItem(idOrName, count) -> count placed into the inventory (the rest lies at the player's feet)
	luaType["addItem"] = [&game](LuaCreature& luaCreature, sol::object item, sol::optional<int> count) -> int {
		Player* player = game.getPlayer(luaCreature.id);
		const auto id = itemArg(game, item);
		if (!player || !id) {
			return 0;
		}
		return game.giveItem(*player, Item(*id, countArg(count)));
	};
	luaType["removeItem"] = [&game](LuaCreature& luaCreature, sol::object item, sol::optional<int> count) {
		Player* player = game.getPlayer(luaCreature.id);
		const auto id = itemArg(game, item);
		return player && id && game.takeItem(*player, *id, countArg(count));
	};
	luaType["getItemCount"] = [&game](LuaCreature& luaCreature, sol::object item) -> int64_t {
		const Player* player = game.getPlayer(luaCreature.id);
		const auto id = itemArg(game, item);
		return player && id ? int64_t(game.itemCount(*player, *id)) : 0;
	};
	luaType["removeInventoryItem"] = [&game](LuaCreature& luaCreature, int slot, sol::optional<int> count) {
		Player* player = game.getPlayer(luaCreature.id);
		return player && slot >= 0 && slot < 256 && game.removeInventoryItem(*player, uint8_t(slot), countArg(count));
	};
	luaType["getEquipment"] = [&game](LuaCreature& luaCreature, const std::string& slotName,
	                                  sol::this_state luaState) -> sol::object {
		const Player* player = game.getPlayer(luaCreature.id);
		EquipSlot slot;
		if (!player || !parseEquipSlot(slotName, slot)) {
			return sol::lua_nil;
		}
		const auto& item = player->equipment.slot(slot);
		if (!item) {
			return sol::lua_nil;
		}
		const ItemLocation location = ItemLocation::equipment(slot);
		return itemToLua(luaState, game, *item, std::nullopt, &location);
	};
}

void addCreatureStorage(sol::usertype<LuaCreature>& luaType, Game& game)
{
	luaType["getStorage"] = [&game](LuaCreature& luaCreature, const uint64_t key) -> sol::optional<int64_t> {
		const Player* player = game.getPlayer(luaCreature.id);
		if (!player) {
			return sol::nullopt;
		}
		const auto found = player->storage.find(key);
		if (found == player->storage.end()) {
			return sol::nullopt;
		}
		return found->second;
	};
	luaType["setStorage"] = [&game](LuaCreature& luaCreature, const uint64_t key, sol::optional<int64_t> value) {
		Player* player = game.getPlayer(luaCreature.id);
		if (!player) {
			return;
		}
		if (value) {
			player->storage[key] = *value;
		} else {
			player->storage.erase(key);
		}
	};
}

// ------------------------------------------------------------------ Game table

void addGameQueries(sol::table& api, Game& game)
{
	api.set_function("getPlayers", [&game](sol::this_state luaState) {
		sol::state_view lua(luaState);
		sol::table table = lua.create_table();
		int i = 1;
		for (Player* player : game.players()) {
			table[i++] = LuaCreature{player->id()};
		}
		return table;
	});
	api.set_function("getPlayerByName", [&game](const std::string& name) -> sol::optional<LuaCreature> {
		if (Player* player = game.getPlayerByName(name)) {
			return LuaCreature{player->id()};
		}
		return sol::nullopt;
	});
	api.set_function("getCreature", [&game](uint32_t id) -> sol::optional<LuaCreature> {
		if (game.getCreature(id)) {
			return LuaCreature{id};
		}
		return sol::nullopt;
	});
	api.set_function("isWalkable", [&game](sol::table position) {
		const Tile* tile = g_map.getTile(positionFromLua(position));
		return tile && tile->isFree(game.items());
	});
	api.set_function("getItemName", [&game](int id) -> std::string {
		const ItemType* itemType = id > 0 && id <= 0xFFFF ? game.items().get(uint16_t(id)) : nullptr;
		return itemType ? itemType->name : "";
	});
}

void addGameWorldApi(sol::table& api, Game& game)
{
	api.set_function("broadcast", [&game](const std::string& text) { game.broadcast(text); });
	// Game.sendEffect(pos, effect): effect id or name (Data/assets.json)
	api.set_function("sendEffect", [&game](sol::table position, sol::object effect) {
		const auto id = assetArg(
		    effect, [&](const std::string& effectName) { return game.assets().effectId(effectName); }, "effect");
		if (id && game.assets().effect(*id)) {
			game.sendEffect(positionFromLua(position), EffectId(*id));
		}
	});
	// Game.sendDistanceEffect(fromPos, toPos, missile): a missile (id or name) flying from one tile to another.
	api.set_function("sendDistanceEffect", [&game](sol::table from, sol::table to, sol::object missile) {
		const auto id = assetArg(
		    missile, [&](const std::string& missileName) { return game.assets().missileId(missileName); }, "missile");
		if (id && game.assets().missile(*id)) {
			game.sendDistanceEffect(positionFromLua(from), positionFromLua(to), MissileId(*id));
		}
	});
	api.set_function("createItem", [&game](sol::table position, sol::object item, sol::optional<int> count) {
		const auto id = itemArg(game, item);
		// larger counts are split into several stacks of the type's maxStack
		return id && game.addItem(positionFromLua(position), Item(*id, countArg(count)));
	});
	api.set_function("removeItem", [&game](sol::table position, sol::object item, sol::optional<int> count) {
		const auto id = itemArg(game, item);
		return id && game.removeItem(positionFromLua(position), *id, countArg(count));
	});
	// Game.setChunkPermanent(pos, permanent): the chunk containing pos is never unloaded while permanent.
	api.set_function("setChunkPermanent", [](sol::table position, bool permanent) {
		g_map.setChunkPermanent(Map::chunkKeyOf(positionFromLua(position)), permanent);
		return true;
	});
	api.set_function("isChunkPermanent", [](sol::table position) {
		return g_map.isChunkPermanent(Map::chunkKeyOf(positionFromLua(position)));
	});
	api.set_function("isChunkLoaded", [](sol::table position) {
		return g_map.isChunkLoaded(Map::chunkKeyOf(positionFromLua(position)));
	});
}

void addGameCreatureApi(sol::table& api, Game& game)
{
	api.set_function("removeNpc", [&game](LuaCreature luaCreature) { game.removeNpc(luaCreature.id); });
	api.set_function("createMonster",
	                 [&game](const std::string& name, sol::table position) -> sol::optional<LuaCreature> {
		                 Monster* monster = game.createMonster(name, positionFromLua(position));
		                 if (!monster) {
			                 return sol::nullopt;
		                 }
		                 return LuaCreature{monster->id()};
	                 });
	api.set_function("removeCreature", [&game](LuaCreature luaCreature) {
		const Creature* creature = game.getCreature(luaCreature.id);
		if (creature && !creature->isPlayer()) {
			game.removeCreature(luaCreature.id);
		}
	});
}

} // namespace

ScriptEngine::ScriptEngine(Game& game) : m_game(game) {}

ScriptEngine::~ScriptEngine() { clearHandlers(); }

// Lua functions hold references into the state: drop them before the state goes away.
void ScriptEngine::clearHandlers()
{
	if (!m_impl) {
		return;
	}
	m_impl->creatureEvents.clear();
	m_impl->globalEvents.clear();
	m_impl->talkActions.clear();
	m_impl->spells.clear();
	m_impl->useByActionId.clear();
	m_impl->useByItemId.clear();
	m_impl->stepInByActionId.clear();
	m_impl->stepInByItemId.clear();
	m_impl->callbacks.clear();
	for (const auto& [taskId, callback] : m_impl->scheduledEvents) {
		m_game.dispatcher().cancel(taskId);
	}
	m_impl->scheduledEvents.clear();
	m_impl->npcs.clear();
}

bool ScriptEngine::load(const std::filesystem::path& luaDirectory)
{
	m_luaDirectory = luaDirectory;
	m_impl = std::make_unique<Impl>();
	openSandbox();
	registerConstants();
	registerCreatureApi();
	registerScriptFunctions();
	registerEngineApi();
	registerGameApi();
	m_errors = 0;
	const size_t count = runScripts();
	log::info(
	    "LuaJIT ({}) loaded {} script files: {} creature events, {} global events, {} talk actions, {} spells, {} "
	    "actions, {} errors",
	    LUAJIT_VERSION, count, m_impl->creatureEvents.size(), m_impl->globalEvents.size(), m_impl->talkActions.size(),
	    m_impl->spells.size(), m_impl->useByActionId.size() + m_impl->useByItemId.size(), m_errors);
	return m_errors == 0;
}

// Standard libraries without file/process access.
void ScriptEngine::openSandbox()
{
	auto& lua = m_impl->lua;
	lua.open_libraries(sol::lib::base, sol::lib::package, sol::lib::string, sol::lib::table, sol::lib::math,
	                   sol::lib::bit32, sol::lib::jit);
	lua["dofile"] = sol::lua_nil;
	lua["loadfile"] = sol::lua_nil;
	lua["package"]["path"] = (m_luaDirectory / "modules" / "?.lua").generic_string();
	lua["package"]["cpath"] = "";
	lua.set_function("print", &luaPrint);
}

// Directions and message types are part of the protocol; effects, missiles and outfits come from the assets
// (EFFECT_<NAME>, MISSILE_<NAME>, OUTFIT_<NAME>).
void ScriptEngine::registerConstants()
{
	auto& lua = m_impl->lua;
	lua["DIRECTION_NORTH"] = int(Direction::North);
	lua["DIRECTION_EAST"] = int(Direction::East);
	lua["DIRECTION_SOUTH"] = int(Direction::South);
	lua["DIRECTION_WEST"] = int(Direction::West);
	lua["MESSAGE_STATUS"] = int(MessageType::Status);
	lua["MESSAGE_EVENT"] = int(MessageType::Event);
	lua["MESSAGE_WARNING"] = int(MessageType::Warning);
	lua["MESSAGE_LOOK"] = int(MessageType::Look);
	const Assets& assets = m_game.assets();
	for (const AnimationType& effect : assets.effects()) {
		lua["EFFECT_" + constantName(effect.name)] = effect.id;
	}
	for (const AnimationType& missile : assets.missiles()) {
		lua["MISSILE_" + constantName(missile.name)] = missile.id;
	}
	for (const OutfitType& outfit : assets.outfits()) {
		lua["OUTFIT_" + constantName(outfit.name)] = outfit.id;
	}
}

void ScriptEngine::registerCreatureApi()
{
	sol::usertype<LuaCreature> type = m_impl->lua.new_usertype<LuaCreature>("Creature", sol::no_constructor);
	addCreatureQueries(type, m_game);
	addCreatureStats(type, m_game);
	addCreatureActions(type, m_game);
	addCreatureEvents(type, m_game, *this);
	addPlayerItems(type, m_game);
	addCreatureStorage(type, m_game);
	Impl* impl = m_impl.get();
	type["data"] = [impl](LuaCreature& luaCreature) -> sol::object {
		const auto found = impl->npcs.find(luaCreature.id);
		if (found == impl->npcs.end()) {
			return sol::lua_nil;
		}
		return found->second.data;
	};
}

// addEvent, stopEvent.
void ScriptEngine::registerScriptFunctions()
{
	auto& lua = m_impl->lua;
	Impl* impl = m_impl.get();
	// addEvent(delayMs, callback) -> event id; the callback runs once on the game dispatcher.
	lua.set_function("addEvent", [this, impl](int delayMilliseconds, sol::protected_function callback) {
		auto taskIdHolder = std::make_shared<TaskDispatcher::TaskId>(TaskDispatcher::INVALID_TASK);
		const TaskDispatcher::TaskId taskId =
		    m_game.dispatcher().schedule(std::chrono::milliseconds(std::max(0, delayMilliseconds)),
		                                 [this, taskIdHolder] { runScheduledEvent(*taskIdHolder); });
		*taskIdHolder = taskId;
		impl->scheduledEvents.emplace(taskId, std::move(callback));
		return taskId;
	});
	// stopEvent(id) -> true when the event was still pending and is now cancelled.
	lua.set_function("stopEvent", [this, impl](TaskDispatcher::TaskId taskId) {
		if (impl->scheduledEvents.erase(taskId) == 0) {
			return false;
		}
		return m_game.dispatcher().cancel(taskId);
	});
}

// The low-level registration functions behind the script objects of Lua/lib/core.lua.
void ScriptEngine::registerEngineApi()
{
	sol::table api = m_impl->lua.create_named_table("Engine");
	Impl* impl = m_impl.get();
	Game& game = m_game;
	api.set_function("registerCreatureEvent",
	                 [impl](const std::string& name, const std::string& type, sol::protected_function function) {
		                 if (!isOneOf(kCreatureEventTypes, type)) {
			                 throw std::runtime_error("unknown creature event type '" + type + "'");
		                 }
		                 impl->creatureEvents[name][type] = std::move(function);
	                 });
	api.set_function(
	    "registerGlobalEvent", [impl](const std::string& name, const std::string& type,
	                                  sol::protected_function function, sol::optional<int> intervalMilliseconds) {
		    if (!isOneOf(kGlobalEventTypes, type)) {
			    throw std::runtime_error("unknown global event type '" + type + "'");
		    }
		    Impl::GlobalEvent globalEvent{name, type, std::move(function),
		                                  std::chrono::milliseconds(std::max(50, intervalMilliseconds.value_or(1000)))};
		    globalEvent.nextRun = Clock::now() + globalEvent.interval;
		    impl->globalEvents.push_back(std::move(globalEvent));
	    });
	api.set_function("registerTalkAction", [impl](const std::string& words, sol::protected_function function) {
		if (words.empty()) {
			throw std::runtime_error("talk action without words");
		}
		impl->talkActions.emplace_back(words, std::move(function));
	});
	api.set_function("registerSpell", [impl, &game](sol::table definition) {
		Spell spell = parseSpell(definition, game);
		const std::string key = lowercase(spell.words);
		if (!impl->spells.emplace(key, std::move(spell)).second) {
			throw std::runtime_error("spell '" + key + "' is already registered");
		}
	});
	// registerAction("id" | "aid", value, onUse) / registerMoveEvent("id" | "aid", value, onStepIn)
	const auto keyed = [](const std::string& kind, int value) {
		if ((kind != "id" && kind != "aid") || value <= 0 || value > 0xFFFF) {
			throw std::runtime_error("expected \"id\" or \"aid\" and a value in 1..65535");
		}
		return uint16_t(value);
	};
	api.set_function(
	    "registerAction", [impl, keyed](const std::string& kind, int value, sol::protected_function function) {
		    (kind == "aid" ? impl->useByActionId : impl->useByItemId)[keyed(kind, value)] = std::move(function);
	    });
	api.set_function(
	    "registerMoveEvent", [impl, keyed](const std::string& kind, int value, sol::protected_function function) {
		    (kind == "aid" ? impl->stepInByActionId : impl->stepInByItemId)[keyed(kind, value)] = std::move(function);
	    });
	api.set_function("registerCallback", [impl](const std::string& type, sol::protected_function function) {
		if (!isOneOf(kCallbackTypes, type)) {
			throw std::runtime_error("unknown event callback '" + type + "'");
		}
		impl->callbacks[type].push_back(std::move(function));
	});
	api.set_function("registerMonsterType", [&game](sol::table definition) {
		std::string error;
		if (!game.registerMonsterType(parseMonsterType(definition, game), error)) {
			throw std::runtime_error(error);
		}
	});
	api.set_function("registerSpawn", [&game](sol::table definition) { game.addSpawn(parseSpawn(definition, game)); });
	// Engine.setItemAttributes(idOrName, {slot, attack, defense, armor, maxHealth, speed})
	api.set_function("setItemAttributes", [&game](sol::object item, sol::table definition) {
		const auto id = itemArg(game, item);
		if (!id) {
			throw std::runtime_error("setItemAttributes: expected an item id or name");
		}
		game.mutableItems().getMutable(*id)->attributes = parseItemAttributes(definition);
	});
	api.set_function("itemId", [&game](const std::string& name) -> sol::optional<int> {
		if (const ItemType* type = game.items().findByName(name)) {
			return int(type->id);
		}
		return sol::nullopt;
	});
}

void ScriptEngine::registerGameApi()
{
	sol::table api = m_impl->lua.create_named_table("Game");
	addGameQueries(api, m_game);
	addGameWorldApi(api, m_game);
	addGameCreatureApi(api, m_game);
	Impl* impl = m_impl.get();
	api.set_function("time", [impl] {
		return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - impl->startTime).count();
	});
	registerNpcApi();
}

// Game.createNpc{name, outfit, pos, radius, onThink, onHear}
void ScriptEngine::registerNpcApi()
{
	sol::table api = m_impl->lua["Game"];
	Game& game = m_game;
	Impl* impl = m_impl.get();
	api.set_function("createNpc", [&game, impl](sol::table definition) -> sol::optional<LuaCreature> {
		const std::string name = definition.get_or<std::string>("name", "NPC");
		const auto outfit = assetArg(
		    definition["outfit"], [&](const std::string& outfitName) { return game.assets().outfitId(outfitName); },
		    "outfit");
		Npc* npc = game.createNpc(name, outfit.value_or(0), positionFromLua(definition.get<sol::table>("position")));
		if (!npc) {
			return sol::nullopt;
		}
		npc->wanderRadius = std::clamp(definition.get_or("radius", 3), 0, 20);
		Impl::NpcScript npcScript;
		if (auto function = optionalFunction(definition, "onThink")) {
			npcScript.think = *function;
		}
		if (auto function = optionalFunction(definition, "onHear")) {
			npcScript.hear = *function;
		}
		npcScript.data = impl->lua.create_table();
		impl->npcs[npc->id()] = std::move(npcScript);
		return LuaCreature{npc->id()};
	});
}

// ------------------------------------------------------------------ script files

// lib first (script objects), then what the others refer to: items and monsters before the world (spawns, NPCs).
size_t ScriptEngine::runScripts()
{
	size_t count = 0;
	for (const char* subdirectory : {"lib", "items", "monsters", "spells", "events", "scripts", "world"}) {
		count += runDirectory(m_luaDirectory / subdirectory);
	}
	return count;
}

size_t ScriptEngine::runDirectory(const std::filesystem::path& directory)
{
	std::error_code errorCode;
	std::vector<std::filesystem::path> files;

	for (const auto& entry : std::filesystem::recursive_directory_iterator(directory, errorCode)) {
		if (entry.is_regular_file() && entry.path().extension() == ".lua") {
			files.push_back(entry.path());
		}
	}

	std::sort(files.begin(), files.end());

	for (const auto& file : files) {
		runFile(file);
	}

	return files.size();
}

void ScriptEngine::runFile(const std::filesystem::path& file)
{
	auto result = m_impl->lua.safe_script_file(file.string(), sol::script_pass_on_error, sol::load_mode::text);
	if (!result.valid()) {
		sol::error error = result;
		++m_errors;
		log::error("Lua load error {}: {}", file.string(), error.what());
	}
}

bool ScriptEngine::reload()
{
	log::info("Reloading Lua scripts...");
	clearHandlers();
	m_impl.reset();
	return load(m_luaDirectory);
}

bool ScriptEngine::runString(const std::string& code, std::string& error)
{
	if (!m_impl) {
		error = "scripts not loaded";
		return false;
	}
	auto result = m_impl->lua.safe_script(code, sol::script_pass_on_error, "=console", sol::load_mode::text);
	if (!result.valid()) {
		sol::error luaError = result;
		error = luaError.what();
		return false;
	}
	return true;
}

// ------------------------------------------------------------------ global events

void ScriptEngine::onStartup()
{
	if (!m_impl) {
		return;
	}
	const auto events = m_impl->globalEvents; // copy: handlers may register more
	for (const auto& event : events) {
		if (event.type == "startup") {
			safeCall(event.handler, m_errors, "global event " + event.name);
		}
	}
}

void ScriptEngine::onShutdown()
{
	if (!m_impl) {
		return;
	}
	const auto events = m_impl->globalEvents;
	for (const auto& event : events) {
		if (event.type == "shutdown") {
			safeCall(event.handler, m_errors, "global event " + event.name);
		}
	}
}

void ScriptEngine::onGlobalThink(Clock::time_point now)
{
	if (!m_impl) {
		return;
	}
	std::vector<std::pair<std::string, sol::protected_function>> due;
	int64_t interval = 0;
	for (auto& event : m_impl->globalEvents) {
		if (event.type == "think" && now >= event.nextRun) {
			event.nextRun = now + event.interval;
			interval = event.interval.count();
			due.emplace_back(event.name, event.handler);
		}
	}
	for (const auto& [name, handler] : due) {
		safeCall(handler, m_errors, "global event " + name, interval);
	}
}

// ------------------------------------------------------------------ creature events

bool ScriptEngine::hasCreatureEvent(const std::string& name) const
{
	return m_impl && m_impl->creatureEvents.contains(name);
}

template <class... Args>
void ScriptEngine::fireCreatureEvent(Creature& creature, const char* type, Args&&... args)
{
	if (!m_impl || creature.events.empty()) {
		return;
	}
	const std::vector<std::string> names = creature.events; // copy: handlers may (un)register events
	for (const std::string& name : names) {
		const auto event = m_impl->creatureEvents.find(name);
		if (event == m_impl->creatureEvents.end()) {
			continue;
		}
		const auto handler = event->second.find(type);
		if (handler != event->second.end()) {
			const sol::protected_function function = handler->second;
			safeCall(function, m_errors, name + " " + type, args...);
		}
	}
}

// Login and logout events fire for every player.
void ScriptEngine::onLogin(Player& player)
{
	if (!m_impl) {
		return;
	}
	std::vector<std::pair<std::string, sol::protected_function>> handlers;
	for (const auto& [name, types] : m_impl->creatureEvents) {
		if (auto found = types.find("login"); found != types.end()) {
			handlers.emplace_back(name, found->second);
		}
	}
	for (const auto& [name, function] : handlers) {
		safeCall(function, m_errors, name + " login", LuaCreature{player.id()});
	}
}

void ScriptEngine::onLogout(Player& player)
{
	if (!m_impl) {
		return;
	}
	std::vector<std::pair<std::string, sol::protected_function>> handlers;
	for (const auto& [name, types] : m_impl->creatureEvents) {
		if (auto found = types.find("logout"); found != types.end()) {
			handlers.emplace_back(name, found->second);
		}
	}
	for (const auto& [name, function] : handlers) {
		safeCall(function, m_errors, name + " logout", LuaCreature{player.id()});
	}
}

void ScriptEngine::onMove(Player& player, const Position& from, const Position& to)
{
	if (m_impl) {
		fireCreatureEvent(player, "move", LuaCreature{player.id()}, positionToLua(m_impl->lua, from),
		                  positionToLua(m_impl->lua, to));
	}
}

void ScriptEngine::onThink(Creature& creature, int intervalMilliseconds)
{
	fireCreatureEvent(creature, "think", LuaCreature{creature.id()}, intervalMilliseconds);
}

int ScriptEngine::onHealthChange(Creature& creature, Creature* attacker, int delta)
{
	if (!m_impl || creature.events.empty()) {
		return delta;
	}
	const std::vector<std::string> names = creature.events;
	for (const std::string& name : names) {
		const auto event = m_impl->creatureEvents.find(name);
		if (event == m_impl->creatureEvents.end()) {
			continue;
		}
		const auto handler = event->second.find("healthchange");
		if (handler == event->second.end()) {
			continue;
		}
		const sol::protected_function function = handler->second;
		auto result = safeCall(function, m_errors, name + " healthchange", LuaCreature{creature.id()},
		                       creatureOrNil(m_impl->lua, attacker), delta);
		if (result.valid() && result.get_type() == sol::type::number) {
			delta = std::clamp(result.get<int>(), -1000000, 1000000);
		}
	}
	return delta;
}

void ScriptEngine::onAdvance(Player& player, int oldLevel, int newLevel)
{
	fireCreatureEvent(player, "advance", LuaCreature{player.id()}, oldLevel, newLevel);
}

void ScriptEngine::onDeath(Creature& creature, Creature* killer, uint16_t corpseId, const Position& position)
{
	if (m_impl) {
		fireCreatureEvent(creature, "death", LuaCreature{creature.id()}, creatureOrNil(m_impl->lua, killer), corpseId,
		                  positionToLua(m_impl->lua, position));
	}
}

void ScriptEngine::onKill(Creature& killer, Creature& target)
{
	fireCreatureEvent(killer, "kill", LuaCreature{killer.id()}, LuaCreature{target.id()});
}

// ------------------------------------------------------------------ event callbacks

bool ScriptEngine::callbackTransition(Player& player, const Transition& transition, const Position& from)
{
	if (!m_impl || !m_impl->callbacks.contains("onTransition")) {
		return true;
	}
	auto& lua = m_impl->lua;
	const sol::table info =
	    lua.create_table_with("type", transitionTypeName(transition.type), "destination",
	                          positionToLua(lua, transition.destination), "from", positionToLua(lua, from));
	const auto handlers = m_impl->callbacks["onTransition"];
	for (const auto& function : handlers) {
		if (returnedBool(safeCall(function, m_errors, "onTransition", LuaCreature{player.id()}, info), false)) {
			return false;
		}
	}
	return true;
}

std::string ScriptEngine::callbackLook(Player& player, const Item& item, const std::optional<Position>& position,
                                       std::string description)
{
	if (!m_impl || !m_impl->callbacks.contains("onLook")) {
		return description;
	}
	auto& lua = m_impl->lua;
	const auto handlers = m_impl->callbacks["onLook"];
	for (const auto& function : handlers) {
		auto result =
		    safeCall(function, m_errors, "onLook", LuaCreature{player.id()}, itemToLua(lua, m_game, item, position),
		             optionalPositionToLua(lua, position), description);
		if (result.valid() && result.get_type() == sol::type::string) {
			description = result.get<std::string>().substr(0, 1024);
		}
	}
	return description;
}

bool ScriptEngine::callbackMoveItem(Player& player, const Item& item, uint16_t count, const ItemLocation& from,
                                    const ItemLocation& to)
{
	if (!m_impl || !m_impl->callbacks.contains("onMoveItem")) {
		return true;
	}
	auto& lua = m_impl->lua;
	const auto handlers = m_impl->callbacks["onMoveItem"];
	for (const auto& function : handlers) {
		if (returnedBool(
		        safeCall(function, m_errors, "onMoveItem", LuaCreature{player.id()}, itemToLua(lua, m_game, item),
		                 count, locationToLua(lua, from), locationToLua(lua, to)),
		        false)) {
			return false;
		}
	}
	return true;
}

bool ScriptEngine::callbackEquip(Player& player, const Item& item, EquipSlot slot)
{
	if (!m_impl || !m_impl->callbacks.contains("onEquip")) {
		return true;
	}
	const auto handlers = m_impl->callbacks["onEquip"];
	for (const auto& function : handlers) {
		if (returnedBool(safeCall(function, m_errors, "onEquip", LuaCreature{player.id()},
		                          itemToLua(m_impl->lua, m_game, item), equipSlotName(slot)),
		                 false)) {
			return false;
		}
	}
	return true;
}

bool ScriptEngine::callbackDeEquip(Player& player, const Item& item, EquipSlot slot)
{
	if (!m_impl || !m_impl->callbacks.contains("onDeEquip")) {
		return true;
	}
	const auto handlers = m_impl->callbacks["onDeEquip"];
	for (const auto& function : handlers) {
		if (returnedBool(safeCall(function, m_errors, "onDeEquip", LuaCreature{player.id()},
		                          itemToLua(m_impl->lua, m_game, item), equipSlotName(slot)),
		                 false)) {
			return false;
		}
	}
	return true;
}

bool ScriptEngine::callbackTargetCombat(Creature& attacker, Creature& target)
{
	if (!m_impl || !m_impl->callbacks.contains("onTargetCombat")) {
		return true;
	}
	const auto handlers = m_impl->callbacks["onTargetCombat"];
	for (const auto& function : handlers) {
		if (returnedBool(
		        safeCall(function, m_errors, "onTargetCombat", LuaCreature{attacker.id()}, LuaCreature{target.id()}),
		        false)) {
			return false;
		}
	}
	return true;
}

uint64_t ScriptEngine::callbackGainExperience(Player& player, Creature* source, uint64_t amount)
{
	if (!m_impl || !m_impl->callbacks.contains("onGainExperience")) {
		return amount;
	}
	const auto handlers = m_impl->callbacks["onGainExperience"];
	for (const auto& function : handlers) {
		auto result = safeCall(function, m_errors, "onGainExperience", LuaCreature{player.id()},
		                       creatureOrNil(m_impl->lua, source), int64_t(amount));
		if (result.valid() && result.get_type() == sol::type::number) {
			amount = uint64_t(std::max<int64_t>(0, result.get<int64_t>()));
		}
	}
	return amount;
}

// ------------------------------------------------------------------ actions, move events, talk actions

bool ScriptEngine::onUse(Player& player, const Item& item, const std::optional<Position>& position,
                         const ItemLocation& location)
{
	if (!m_impl) {
		return false;
	}
	sol::protected_function function;
	if (auto found = m_impl->useByActionId.find(item.actionId); item.actionId && found != m_impl->useByActionId.end()) {
		function = found->second;
	} else if (auto byItem = m_impl->useByItemId.find(item.typeId); byItem != m_impl->useByItemId.end()) {
		function = byItem->second;
	} else {
		return false;
	}
	auto& lua = m_impl->lua;
	auto result = safeCall(function, m_errors, "onUse", LuaCreature{player.id()},
	                       itemToLua(lua, m_game, item, position, &location), optionalPositionToLua(lua, position));
	return !returnedBool(result, false); // handled unless the script explicitly returns false
}

bool ScriptEngine::hasStepIn(const Item& item) const
{
	return m_impl && ((item.actionId && m_impl->stepInByActionId.contains(item.actionId)) ||
	                  m_impl->stepInByItemId.contains(item.typeId));
}

void ScriptEngine::onStepIn(Creature& creature, const Item& item, const Position& position)
{
	if (!m_impl) {
		return;
	}
	sol::protected_function function;
	if (auto found = m_impl->stepInByActionId.find(item.actionId);
	    item.actionId && found != m_impl->stepInByActionId.end()) {
		function = found->second;
	} else if (auto byItem = m_impl->stepInByItemId.find(item.typeId); byItem != m_impl->stepInByItemId.end()) {
		function = byItem->second;
	} else {
		return;
	}
	safeCall(function, m_errors, "onStepIn", LuaCreature{creature.id()}, itemToLua(m_impl->lua, m_game, item, position),
	         positionToLua(m_impl->lua, position));
}

// Spell lookup by incantation; case-insensitive like the chat text.
const Spell* ScriptEngine::findSpell(const std::string& words) const
{
	if (!m_impl) {
		return nullptr;
	}
	const auto found = m_impl->spells.find(lowercase(words));
	return found == m_impl->spells.end() ? nullptr : &found->second;
}

// "!words" or "!words param": the talk action takes the text unless it returns false.
bool ScriptEngine::onSay(Player& player, const std::string& text)
{
	if (!m_impl) {
		return false;
	}
	const auto actions = m_impl->talkActions;
	for (const auto& [words, function] : actions) {
		if (text != words &&
		    !(text.size() > words.size() && text.compare(0, words.size(), words) == 0 && text[words.size()] == ' ')) {
			continue;
		}
		const std::string parameter = text.size() > words.size() ? text.substr(words.size() + 1) : std::string();
		return !returnedBool(
		    safeCall(function, m_errors, "talk action " + words, LuaCreature{player.id()}, words, parameter), false);
	}
	return false;
}

// ------------------------------------------------------------------ npcs

void ScriptEngine::onNpcThink(Npc& npc)
{
	if (!m_impl) {
		return;
	}
	const auto found = m_impl->npcs.find(npc.id());
	if (found == m_impl->npcs.end() || !found->second.think.valid()) {
		return;
	}
	const auto function = found->second.think;
	safeCall(function, m_errors, "npc onThink", LuaCreature{npc.id()});
}

void ScriptEngine::onNpcHear(Npc& npc, Player& player, const std::string& text)
{
	if (!m_impl) {
		return;
	}
	const auto found = m_impl->npcs.find(npc.id());
	if (found == m_impl->npcs.end() || !found->second.hear.valid()) {
		return;
	}
	const auto function = found->second.hear;
	safeCall(function, m_errors, "npc onHear", LuaCreature{npc.id()}, LuaCreature{player.id()}, text);
}

void ScriptEngine::onNpcRemoved(uint32_t npcId)
{
	if (m_impl) {
		m_impl->npcs.erase(npcId);
	}
}

void ScriptEngine::runScheduledEvent(TaskDispatcher::TaskId taskId)
{
	if (!m_impl) {
		return;
	}
	const auto found = m_impl->scheduledEvents.find(taskId);
	if (found == m_impl->scheduledEvents.end()) {
		return;
	}
	const sol::protected_function callback = std::move(found->second);
	m_impl->scheduledEvents.erase(found);
	safeCall(callback, m_errors, "addEvent");
}

} // namespace g2d
