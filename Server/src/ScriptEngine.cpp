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
	std::unordered_map<uint16_t, sol::protected_function> useByActionId, useByItemId, stepInByActionId, stepInByItemId;
	std::map<std::string, std::vector<sol::protected_function>> callbacks; // EventCallback type -> handlers
	// addEvent callbacks waiting in the game scheduler, keyed by scheduler task id.
	std::unordered_map<Scheduler::TaskId, sol::protected_function> scheduledEvents;
	struct NpcScript
	{
		sol::protected_function think, hear;
		sol::table data;
	};
	std::unordered_map<uint32_t, NpcScript> npcs;
	Clock::time_point startTime = Clock::now();
};

namespace {

sol::table posToLua(sol::state_view lua, const Position& p)
{
	return lua.create_table_with("x", p.x, "y", p.y, "z", p.z);
}

Position posFromLua(const sol::table& t)
{
	const int x = t.get_or("x", -1), y = t.get_or("y", -1), z = t.get_or("z", -1);
	if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
		throw std::runtime_error("invalid position table");
	}
	return {uint16_t(x), uint16_t(y), uint8_t(z)};
}

sol::object optionalPosToLua(sol::state_view lua, const std::optional<Position>& pos)
{
	return pos ? sol::object(posToLua(lua, *pos)) : sol::object(sol::lua_nil);
}

// {id, count, actionId, name} plus where the item is (position / slot / equipSlot when known).
sol::table itemToLua(sol::state_view lua, const Game& g, const Item& item,
                     const std::optional<Position>& pos = std::nullopt, const ItemLocation* location = nullptr)
{
	const ItemType* type = g.items().get(item.typeId);
	sol::table t = lua.create_table_with("id", item.typeId, "count", item.count, "actionId", item.actionId, "name",
	                                     type ? type->name : std::string());
	if (pos) {
		t["position"] = posToLua(lua, *pos);
	}
	if (location && location->type == ItemLocationType::Inventory) {
		t["slot"] = location->slot;
	} else if (location && location->type == ItemLocationType::Equipment) {
		t["equipSlot"] = equipSlotName(static_cast<EquipSlot>(location->slot));
	}
	return t;
}

sol::table locationToLua(sol::state_view lua, const ItemLocation& location)
{
	switch (location.type) {
		case ItemLocationType::World:
			return lua.create_table_with("type", "world", "position", posToLua(lua, location.position));
		case ItemLocationType::Inventory:
			return lua.create_table_with("type", "inventory", "slot", location.slot);
		case ItemLocationType::Equipment:
			return lua.create_table_with("type", "equipment", "slot",
			                             equipSlotName(static_cast<EquipSlot>(location.slot)));
	}
	return lua.create_table();
}

sol::object creatureOrNil(sol::state_view lua, const Creature* c)
{
	return c ? sol::make_object(lua, LuaCreature{c->id()}) : sol::object(sol::lua_nil);
}

template <class... Args>
sol::protected_function_result safeCall(const sol::protected_function& fn, size_t& errors, const std::string& what,
                                        Args&&... args)
{
	sol::protected_function_result r = fn(std::forward<Args>(args)...);
	if (!r.valid()) {
		sol::error err = r;
		++errors;
		log::error("Lua error in {}: {}", what, err.what());
	}
	return r;
}

bool returnedBool(const sol::protected_function_result& r, bool value)
{
	return r.valid() && r.get_type() == sol::type::boolean && r.get<bool>() == value;
}

bool isValidDirectionValue(int dir) { return dir >= 0 && dir <= 3; }

std::optional<sol::protected_function> optionalFunction(const sol::table& def, const char* key)
{
	if (auto f = def.get<sol::optional<sol::protected_function>>(key)) {
		return *f;
	}
	return std::nullopt;
}

// "energy-bolt" -> "ENERGY_BOLT"
std::string constantName(const std::string& name)
{
	std::string out;
	for (char ch : name) {
		out.push_back(std::isalnum(static_cast<unsigned char>(ch)) ? char(std::toupper(static_cast<unsigned char>(ch)))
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

std::optional<uint16_t> itemArg(const Game& g, const sol::object& value)
{
	if (value.is<int>()) {
		const int id = value.as<int>();
		if (id <= 0 || id > 0xFFFF || !g.items().get(uint16_t(id))) {
			throw std::runtime_error("unknown item id " + std::to_string(id));
		}
		return uint16_t(id);
	}
	if (value.is<std::string>()) {
		if (const ItemType* type = g.items().findByName(value.as<std::string>())) {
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
void luaPrint(sol::variadic_args va, sol::this_state ts)
{
	sol::state_view lua(ts);
	sol::protected_function tostring = lua["tostring"];
	std::string line;
	for (auto v : va) {
		if (!line.empty()) {
			line += "\t";
		}
		sol::object o = v;
		auto r = tostring(o);
		line += r.valid() ? r.get<std::string>() : "?";
	}
	log::info("[lua] {}", line);
}

// ------------------------------------------------------------------ definitions registered by scripts

MonsterType parseMonsterType(const sol::table& def, const Game& g)
{
	MonsterType t;
	t.name = def.get<std::string>("name").substr(0, 32);
	const auto outfitByName = [&](const std::string& n) { return g.assets().outfitId(n); };
	if (auto outfit = assetArg(def["outfit"], outfitByName, "outfit")) {
		t.outfit = *outfit;
	}
	t.health = std::max(1, def.get_or("health", t.health));
	t.stepMs = std::clamp(def.get_or("stepMs", t.stepMs), 100, 5000);
	t.armor = std::max(0, def.get_or("armor", t.armor));
	t.defense = std::clamp(def.get_or("defense", t.defense), 0, 90);
	t.experience = std::max(0, def.get_or("experience", t.experience));
	t.viewRange = std::clamp(def.get_or("viewRange", t.viewRange), 1, 8);
	t.passive = def.get_or("passive", t.passive);
	if (const sol::optional<sol::table> attack = def["attack"]) {
		t.minDamage = std::max(0, attack->get_or("min", t.minDamage));
		t.maxDamage = std::max(t.minDamage, attack->get_or("max", t.maxDamage));
		t.attackMs = std::clamp(attack->get_or("interval", t.attackMs), 200, 20000);
		t.range = std::clamp(attack->get_or("range", t.range), 1, 7);
		const auto missileByName = [&](const std::string& n) { return g.assets().missileId(n); };
		if (auto missile = assetArg((*attack)["missile"], missileByName, "missile")) {
			t.missile = MissileId(*missile);
		}
	}
	if (auto corpse = itemArg(g, def["corpse"])) {
		t.corpse = *corpse;
	}
	if (const sol::optional<sol::table> events = def["events"]) {
		for (const auto& [key, value] : *events) {
			t.events.push_back(value.as<std::string>());
		}
	}
	return t;
}

Spawn parseSpawn(const sol::table& def, const Game& g)
{
	Spawn s;
	s.center = posFromLua(def.get<sol::table>("center"));
	s.radius = std::clamp(def.get_or("radius", s.radius), 0, 15);
	s.respawnSec = std::clamp(def.get_or("respawn", s.respawnSec), 1, 86400);
	for (const auto& [key, value] : def.get<sol::table>("monsters")) {
		const sol::table entry = value.as<sol::table>();
		Spawn::Entry e;
		e.monster = entry.get<std::string>("name");
		e.count = std::clamp(entry.get_or("count", 1), 0, 50);
		if (!g.monsterType(e.monster)) {
			throw std::runtime_error("spawn: unknown monster '" + e.monster + "'");
		}
		s.monsters.push_back(std::move(e));
	}
	if (s.monsters.empty()) {
		throw std::runtime_error("spawn without monsters");
	}
	return s;
}

ItemAttributes parseItemAttributes(const sol::table& def)
{
	ItemAttributes a;
	if (const sol::optional<std::string> slot = def["slot"]) {
		EquipSlot parsed;
		if (!parseEquipSlot(*slot, parsed)) {
			throw std::runtime_error("unknown equipment slot '" + *slot + "'");
		}
		a.slot = parsed;
	}
	a.attack = std::clamp(def.get_or("attack", 0), -1000, 1000);
	a.defense = std::clamp(def.get_or("defense", 0), -100, 100);
	a.armor = std::clamp(def.get_or("armor", 0), -1000, 1000);
	a.maxHealth = std::clamp(def.get_or("maxHealth", 0), -100000, 100000);
	a.speed = std::clamp(def.get_or("speed", 0), -90, 500);
	return a;
}

// ------------------------------------------------------------------ Creature usertype

void addCreatureQueries(sol::usertype<LuaCreature>& t, Game& g)
{
	t["getId"] = [](LuaCreature& c) { return c.id; };
	t["isValid"] = [&g](LuaCreature& c) { return g.getCreature(c.id) != nullptr; };
	t["isPlayer"] = [&g](LuaCreature& c) {
		const Creature* cr = g.getCreature(c.id);
		return cr && cr->isPlayer();
	};
	t["isNpc"] = [&g](LuaCreature& c) {
		const Creature* cr = g.getCreature(c.id);
		return cr && cr->isNpc();
	};
	t["isMonster"] = [&g](LuaCreature& c) {
		const Creature* cr = g.getCreature(c.id);
		return cr && cr->isMonster();
	};
	t["getName"] = [&g](LuaCreature& c) -> sol::optional<std::string> {
		const Creature* cr = g.getCreature(c.id);
		if (!cr) {
			return sol::nullopt;
		}
		return cr->name();
	};
	t["getPosition"] = [&g](LuaCreature& c, sol::this_state ts) -> sol::object {
		const Creature* cr = g.getCreature(c.id);
		if (!cr) {
			return sol::lua_nil;
		}
		return posToLua(ts, cr->pos);
	};
	t["getDirection"] = [&g](LuaCreature& c) -> int {
		const Creature* cr = g.getCreature(c.id);
		return cr ? int(cr->info.dir) : -1;
	};
	t["getOutfit"] = [&g](LuaCreature& c) -> int {
		const Creature* cr = g.getCreature(c.id);
		return cr ? int(cr->info.outfit) : -1;
	};
	t["getStepMs"] = [&g](LuaCreature& c) -> int {
		const Creature* cr = g.getCreature(c.id);
		return cr ? int(cr->info.stepMs) : 0;
	};
	t["getTarget"] = [&g](LuaCreature& c, sol::this_state ts) -> sol::object {
		const Creature* cr = g.getCreature(c.id);
		return creatureOrNil(ts, cr && cr->attackTarget ? g.getCreature(cr->attackTarget) : nullptr);
	};
}

void addCreatureStats(sol::usertype<LuaCreature>& t, Game& g)
{
	t["getHealth"] = [&g](LuaCreature& c) -> int {
		const Creature* cr = g.getCreature(c.id);
		return cr ? cr->health : 0;
	};
	t["getMaxHealth"] = [&g](LuaCreature& c) -> int {
		const Creature* cr = g.getCreature(c.id);
		return cr ? cr->maxHealth : 0;
	};
	t["addHealth"] = [&g](LuaCreature& c, int amount) {
		Creature* cr = g.getCreature(c.id);
		if (cr && amount != 0) {
			g.changeHealth(*cr, nullptr, std::clamp(amount, -100000, 100000));
		}
	};
	t["getLevel"] = [&g](LuaCreature& c) -> int {
		const Player* p = g.getPlayer(c.id);
		return p ? p->level : 0;
	};
	t["getExperience"] = [&g](LuaCreature& c) -> int64_t {
		const Player* p = g.getPlayer(c.id);
		return p ? int64_t(p->experience) : 0;
	};
	t["addExperience"] = [&g](LuaCreature& c, int64_t amount) {
		Player* p = g.getPlayer(c.id);
		if (p && amount > 0) {
			g.addExperience(*p, uint64_t(amount));
		}
	};
	// Totals of the worn equipment: {attack, defense, armor, maxHealth, speed}.
	t["getEquipmentBonus"] = [&g](LuaCreature& c, sol::this_state ts) -> sol::object {
		const Player* p = g.getPlayer(c.id);
		if (!p) {
			return sol::lua_nil;
		}
		sol::state_view lua(ts);
		return lua.create_table_with("attack", p->bonus.attack, "defense", p->bonus.defense, "armor", p->bonus.armor,
		                             "maxHealth", p->bonus.maxHealth, "speed", p->bonus.speed);
	};
}

void addCreatureActions(sol::usertype<LuaCreature>& t, Game& g)
{
	t["sendMessage"] = [&g](LuaCreature& c, const std::string& text, sol::optional<int> type) {
		if (Player* p = g.getPlayer(c.id)) {
			g.sendTextMessage(*p, text, static_cast<MessageType>(std::clamp(type.value_or(0), 0, 3)));
		}
	};
	t["say"] = [&g](LuaCreature& c, const std::string& text) {
		if (Creature* cr = g.getCreature(c.id)) {
			g.creatureSay(*cr, text.substr(0, 255));
		}
	};
	t["teleport"] = [&g](LuaCreature& c, sol::table pos) {
		Creature* cr = g.getCreature(c.id);
		if (!cr) {
			return false;
		}
		return g.teleportCreature(*cr, posFromLua(pos));
	};
	t["move"] = [&g](LuaCreature& c, int dir) {
		Creature* cr = g.getCreature(c.id);
		if (!cr || !isValidDirectionValue(dir) || Clock::now() < cr->nextStepAt) {
			return false;
		}
		return g.walkCreature(*cr, static_cast<Direction>(dir));
	};
	t["turn"] = [&g](LuaCreature& c, int dir) {
		Creature* cr = g.getCreature(c.id);
		if (cr && isValidDirectionValue(dir)) {
			g.turnCreature(*cr, static_cast<Direction>(dir));
		}
	};
}

// creature:registerEvent(name) / unregisterEvent(name): which CreatureEvents fire for this creature.
void addCreatureEvents(sol::usertype<LuaCreature>& t, Game& g, ScriptEngine& engine)
{
	t["registerEvent"] = [&g, &engine](LuaCreature& c, const std::string& name) {
		Creature* cr = g.getCreature(c.id);
		if (!cr) {
			return false;
		}
		if (!engine.hasCreatureEvent(name)) {
			throw std::runtime_error("registerEvent: no creature event named '" + name + "'");
		}
		return cr->registerEvent(name);
	};
	t["unregisterEvent"] = [&g](LuaCreature& c, const std::string& name) {
		Creature* cr = g.getCreature(c.id);
		return cr && cr->unregisterEvent(name);
	};
	t["getEvents"] = [&g](LuaCreature& c, sol::this_state ts) {
		sol::state_view lua(ts);
		sol::table out = lua.create_table();
		if (const Creature* cr = g.getCreature(c.id)) {
			int i = 1;
			for (const std::string& name : cr->events) {
				out[i++] = name;
			}
		}
		return out;
	};
}

void addPlayerItems(sol::usertype<LuaCreature>& t, Game& g)
{
	// player:addItem(idOrName, count) -> count placed into the inventory (the rest lies at the player's feet)
	t["addItem"] = [&g](LuaCreature& c, sol::object item, sol::optional<int> count) -> int {
		Player* p = g.getPlayer(c.id);
		const auto id = itemArg(g, item);
		if (!p || !id) {
			return 0;
		}
		return g.giveItem(*p, Item(*id, countArg(count)));
	};
	t["removeItem"] = [&g](LuaCreature& c, sol::object item, sol::optional<int> count) {
		Player* p = g.getPlayer(c.id);
		const auto id = itemArg(g, item);
		return p && id && g.takeItem(*p, *id, countArg(count));
	};
	t["getItemCount"] = [&g](LuaCreature& c, sol::object item) -> int64_t {
		const Player* p = g.getPlayer(c.id);
		const auto id = itemArg(g, item);
		return p && id ? int64_t(g.itemCount(*p, *id)) : 0;
	};
	t["removeInventoryItem"] = [&g](LuaCreature& c, int slot, sol::optional<int> count) {
		Player* p = g.getPlayer(c.id);
		return p && slot >= 0 && slot < 256 && g.removeInventoryItem(*p, uint8_t(slot), countArg(count));
	};
	t["getEquipment"] = [&g](LuaCreature& c, const std::string& slotName, sol::this_state ts) -> sol::object {
		const Player* p = g.getPlayer(c.id);
		EquipSlot slot;
		if (!p || !parseEquipSlot(slotName, slot)) {
			return sol::lua_nil;
		}
		const auto& item = p->equipment.slot(slot);
		if (!item) {
			return sol::lua_nil;
		}
		const ItemLocation location = ItemLocation::equipment(slot);
		return itemToLua(ts, g, *item, std::nullopt, &location);
	};
}

void addCreatureStorage(sol::usertype<LuaCreature>& t, Game& g)
{
	t["getStorage"] = [&g](LuaCreature& c, const std::string& key) -> sol::optional<int64_t> {
		const Player* p = g.getPlayer(c.id);
		if (!p) {
			return sol::nullopt;
		}
		const auto it = p->storage.find(key);
		if (it == p->storage.end()) {
			return sol::nullopt;
		}
		return it->second;
	};
	t["setStorage"] = [&g](LuaCreature& c, const std::string& key, sol::optional<int64_t> v) {
		Player* p = g.getPlayer(c.id);
		if (!p) {
			return;
		}
		if (v) {
			p->storage[key] = *v;
		} else {
			p->storage.erase(key);
		}
	};
}

// ------------------------------------------------------------------ Game table

void addGameQueries(sol::table& api, Game& g)
{
	api.set_function("getPlayers", [&g](sol::this_state ts) {
		sol::state_view lua(ts);
		sol::table t = lua.create_table();
		int i = 1;
		for (Player* p : g.players()) {
			t[i++] = LuaCreature{p->id()};
		}
		return t;
	});
	api.set_function("getPlayerByName", [&g](const std::string& name) -> sol::optional<LuaCreature> {
		if (Player* p = g.getPlayerByName(name)) {
			return LuaCreature{p->id()};
		}
		return sol::nullopt;
	});
	api.set_function("getCreature", [&g](uint32_t id) -> sol::optional<LuaCreature> {
		if (g.getCreature(id)) {
			return LuaCreature{id};
		}
		return sol::nullopt;
	});
	api.set_function("isWalkable", [&g](sol::table pos) {
		const Tile* t = g_map.getTile(posFromLua(pos));
		return t && t->isFree(g.items());
	});
	api.set_function("getItemName", [&g](int id) -> std::string {
		const ItemType* t = id > 0 && id <= 0xFFFF ? g.items().get(uint16_t(id)) : nullptr;
		return t ? t->name : "";
	});
}

void addGameWorldApi(sol::table& api, Game& g)
{
	api.set_function("broadcast", [&g](const std::string& text) { g.broadcast(text); });
	// Game.sendEffect(pos, effect): effect id or name (Data/assets.json)
	api.set_function("sendEffect", [&g](sol::table pos, sol::object effect) {
		const auto id = assetArg(effect, [&](const std::string& n) { return g.assets().effectId(n); }, "effect");
		if (id && g.assets().effect(*id)) {
			g.sendEffect(posFromLua(pos), EffectId(*id));
		}
	});
	// Game.sendDistanceEffect(fromPos, toPos, missile): a missile (id or name) flying from one tile to another.
	api.set_function("sendDistanceEffect", [&g](sol::table from, sol::table to, sol::object missile) {
		const auto id = assetArg(missile, [&](const std::string& n) { return g.assets().missileId(n); }, "missile");
		if (id && g.assets().missile(*id)) {
			g.sendDistanceEffect(posFromLua(from), posFromLua(to), MissileId(*id));
		}
	});
	api.set_function("createItem", [&g](sol::table pos, sol::object item, sol::optional<int> count) {
		const auto id = itemArg(g, item);
		// larger counts are split into several stacks of the type's maxStack
		return id && g.addItem(posFromLua(pos), Item(*id, countArg(count)));
	});
	api.set_function("removeItem", [&g](sol::table pos, sol::object item, sol::optional<int> count) {
		const auto id = itemArg(g, item);
		return id && g.removeItem(posFromLua(pos), *id, countArg(count));
	});
	// Game.setChunkPermanent(pos, permanent): the chunk containing pos is never unloaded while permanent.
	api.set_function("setChunkPermanent", [](sol::table pos, bool permanent) {
		g_map.setChunkPermanent(Map::chunkKeyOf(posFromLua(pos)), permanent);
		return true;
	});
	api.set_function("isChunkPermanent",
	                 [](sol::table pos) { return g_map.isChunkPermanent(Map::chunkKeyOf(posFromLua(pos))); });
	api.set_function("isChunkLoaded",
	                 [](sol::table pos) { return g_map.isChunkLoaded(Map::chunkKeyOf(posFromLua(pos))); });
}

void addGameCreatureApi(sol::table& api, Game& g)
{
	api.set_function("removeNpc", [&g](LuaCreature c) { g.removeNpc(c.id); });
	api.set_function("createMonster", [&g](const std::string& name, sol::table pos) -> sol::optional<LuaCreature> {
		Monster* m = g.createMonster(name, posFromLua(pos));
		if (!m) {
			return sol::nullopt;
		}
		return LuaCreature{m->id()};
	});
	api.set_function("removeCreature", [&g](LuaCreature c) {
		const Creature* cr = g.getCreature(c.id);
		if (cr && !cr->isPlayer()) {
			g.removeCreature(c.id);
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
	m_impl->useByActionId.clear();
	m_impl->useByItemId.clear();
	m_impl->stepInByActionId.clear();
	m_impl->stepInByItemId.clear();
	m_impl->callbacks.clear();
	for (const auto& [taskId, callback] : m_impl->scheduledEvents) {
		m_game.scheduler().cancel(taskId);
	}
	m_impl->scheduledEvents.clear();
	m_impl->npcs.clear();
}

bool ScriptEngine::load(const std::filesystem::path& luaDir)
{
	m_luaDir = luaDir;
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
	    "LuaJIT ({}) loaded {} script files: {} creature events, {} global events, {} talk actions, {} actions, {} errors",
	    LUAJIT_VERSION, count, m_impl->creatureEvents.size(), m_impl->globalEvents.size(), m_impl->talkActions.size(),
	    m_impl->useByActionId.size() + m_impl->useByItemId.size(), m_errors);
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
	lua["package"]["path"] = (m_luaDir / "modules" / "?.lua").generic_string();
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
	Impl* im = m_impl.get();
	type["data"] = [im](LuaCreature& c) -> sol::object {
		const auto it = im->npcs.find(c.id);
		if (it == im->npcs.end()) {
			return sol::lua_nil;
		}
		return it->second.data;
	};
}

// addEvent, stopEvent.
void ScriptEngine::registerScriptFunctions()
{
	auto& lua = m_impl->lua;
	Impl* im = m_impl.get();
	// addEvent(delayMs, callback) -> event id; the callback runs once on the game scheduler.
	lua.set_function("addEvent", [this, im](int delayMs, sol::protected_function callback) {
		auto taskIdHolder = std::make_shared<Scheduler::TaskId>(Scheduler::INVALID_TASK);
		const Scheduler::TaskId taskId =
		    m_game.scheduler().schedule(std::chrono::milliseconds(std::max(0, delayMs)),
		                                [this, taskIdHolder] { runScheduledEvent(*taskIdHolder); });
		*taskIdHolder = taskId;
		im->scheduledEvents.emplace(taskId, std::move(callback));
		return taskId;
	});
	// stopEvent(id) -> true when the event was still pending and is now cancelled.
	lua.set_function("stopEvent", [this, im](Scheduler::TaskId taskId) {
		if (im->scheduledEvents.erase(taskId) == 0) {
			return false;
		}
		return m_game.scheduler().cancel(taskId);
	});
}

// The low-level registration functions behind the script objects of Lua/lib/core.lua.
void ScriptEngine::registerEngineApi()
{
	sol::table api = m_impl->lua.create_named_table("Engine");
	Impl* im = m_impl.get();
	Game& g = m_game;
	api.set_function("registerCreatureEvent",
	                 [im](const std::string& name, const std::string& type, sol::protected_function fn) {
		                 if (!isOneOf(kCreatureEventTypes, type)) {
			                 throw std::runtime_error("unknown creature event type '" + type + "'");
		                 }
		                 im->creatureEvents[name][type] = std::move(fn);
	                 });
	api.set_function("registerGlobalEvent", [im](const std::string& name, const std::string& type,
	                                             sol::protected_function fn, sol::optional<int> intervalMs) {
		if (!isOneOf(kGlobalEventTypes, type)) {
			throw std::runtime_error("unknown global event type '" + type + "'");
		}
		Impl::GlobalEvent ev{name, type, std::move(fn),
		                     std::chrono::milliseconds(std::max(50, intervalMs.value_or(1000)))};
		ev.nextRun = Clock::now() + ev.interval;
		im->globalEvents.push_back(std::move(ev));
	});
	api.set_function("registerTalkAction", [im](const std::string& words, sol::protected_function fn) {
		if (words.empty()) {
			throw std::runtime_error("talk action without words");
		}
		im->talkActions.emplace_back(words, std::move(fn));
	});
	// registerAction("id" | "aid", value, onUse) / registerMoveEvent("id" | "aid", value, onStepIn)
	const auto keyed = [](const std::string& kind, int value) {
		if ((kind != "id" && kind != "aid") || value <= 0 || value > 0xFFFF) {
			throw std::runtime_error("expected \"id\" or \"aid\" and a value in 1..65535");
		}
		return uint16_t(value);
	};
	api.set_function("registerAction", [im, keyed](const std::string& kind, int value, sol::protected_function fn) {
		(kind == "aid" ? im->useByActionId : im->useByItemId)[keyed(kind, value)] = std::move(fn);
	});
	api.set_function("registerMoveEvent", [im, keyed](const std::string& kind, int value, sol::protected_function fn) {
		(kind == "aid" ? im->stepInByActionId : im->stepInByItemId)[keyed(kind, value)] = std::move(fn);
	});
	api.set_function("registerCallback", [im](const std::string& type, sol::protected_function fn) {
		if (!isOneOf(kCallbackTypes, type)) {
			throw std::runtime_error("unknown event callback '" + type + "'");
		}
		im->callbacks[type].push_back(std::move(fn));
	});
	api.set_function("registerMonsterType", [&g](sol::table def) {
		std::string error;
		if (!g.registerMonsterType(parseMonsterType(def, g), error)) {
			throw std::runtime_error(error);
		}
	});
	api.set_function("registerSpawn", [&g](sol::table def) { g.addSpawn(parseSpawn(def, g)); });
	// Engine.setItemAttributes(idOrName, {slot, attack, defense, armor, maxHealth, speed})
	api.set_function("setItemAttributes", [&g](sol::object item, sol::table def) {
		const auto id = itemArg(g, item);
		if (!id) {
			throw std::runtime_error("setItemAttributes: expected an item id or name");
		}
		g.mutableItems().getMutable(*id)->attributes = parseItemAttributes(def);
	});
	api.set_function("itemId", [&g](const std::string& name) -> sol::optional<int> {
		if (const ItemType* type = g.items().findByName(name)) {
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
	Impl* im = m_impl.get();
	api.set_function("time", [im] {
		return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - im->startTime).count();
	});
	registerNpcApi();
}

// Game.createNpc{name, outfit, pos, radius, onThink, onHear}
void ScriptEngine::registerNpcApi()
{
	sol::table api = m_impl->lua["Game"];
	Game& g = m_game;
	Impl* im = m_impl.get();
	api.set_function("createNpc", [&g, im](sol::table def) -> sol::optional<LuaCreature> {
		const std::string name = def.get_or<std::string>("name", "NPC");
		const auto outfit =
		    assetArg(def["outfit"], [&](const std::string& n) { return g.assets().outfitId(n); }, "outfit");
		Npc* n = g.createNpc(name, outfit.value_or(0), posFromLua(def.get<sol::table>("pos")));
		if (!n) {
			return sol::nullopt;
		}
		n->wanderRadius = std::clamp(def.get_or("radius", 3), 0, 20);
		Impl::NpcScript s;
		if (auto f = optionalFunction(def, "onThink")) {
			s.think = *f;
		}
		if (auto f = optionalFunction(def, "onHear")) {
			s.hear = *f;
		}
		s.data = im->lua.create_table();
		im->npcs[n->id()] = std::move(s);
		return LuaCreature{n->id()};
	});
}

// ------------------------------------------------------------------ script files

// lib first (script objects), then what the others refer to: items and monsters before the world (spawns, NPCs).
size_t ScriptEngine::runScripts()
{
	size_t count = 0;
	for (const char* dir : {"lib", "items", "monsters", "events", "scripts", "world"}) {
		count += runDirectory(m_luaDir / dir);
	}
	return count;
}

// Runs every *.lua of a directory in name order; returns how many there were.
size_t ScriptEngine::runDirectory(const std::filesystem::path& dir)
{
	std::error_code ec;
	std::vector<std::filesystem::path> files;
	for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
		if (e.is_regular_file() && e.path().extension() == ".lua") {
			files.push_back(e.path());
		}
	}
	std::sort(files.begin(), files.end());
	for (const auto& f : files) {
		runFile(f);
	}
	return files.size();
}

void ScriptEngine::runFile(const std::filesystem::path& file)
{
	auto r = m_impl->lua.safe_script_file(file.string(), sol::script_pass_on_error, sol::load_mode::text);
	if (!r.valid()) {
		sol::error err = r;
		++m_errors;
		log::error("Lua load error {}: {}", file.string(), err.what());
	}
}

bool ScriptEngine::reload()
{
	log::info("Reloading Lua scripts...");
	clearHandlers();
	m_impl.reset();
	return load(m_luaDir);
}

bool ScriptEngine::runString(const std::string& code, std::string& error)
{
	if (!m_impl) {
		error = "scripts not loaded";
		return false;
	}
	auto r = m_impl->lua.safe_script(code, sol::script_pass_on_error, "=console", sol::load_mode::text);
	if (!r.valid()) {
		sol::error e = r;
		error = e.what();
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
	for (const auto& ev : events) {
		if (ev.type == "startup") {
			safeCall(ev.handler, m_errors, "global event " + ev.name);
		}
	}
}

void ScriptEngine::onShutdown()
{
	if (!m_impl) {
		return;
	}
	const auto events = m_impl->globalEvents;
	for (const auto& ev : events) {
		if (ev.type == "shutdown") {
			safeCall(ev.handler, m_errors, "global event " + ev.name);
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
	for (auto& ev : m_impl->globalEvents) {
		if (ev.type == "think" && now >= ev.nextRun) {
			ev.nextRun = now + ev.interval;
			interval = ev.interval.count();
			due.emplace_back(ev.name, ev.handler);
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
void ScriptEngine::fireCreatureEvent(Creature& c, const char* type, Args&&... args)
{
	if (!m_impl || c.events.empty()) {
		return;
	}
	const std::vector<std::string> names = c.events; // copy: handlers may (un)register events
	for (const std::string& name : names) {
		const auto event = m_impl->creatureEvents.find(name);
		if (event == m_impl->creatureEvents.end()) {
			continue;
		}
		const auto handler = event->second.find(type);
		if (handler != event->second.end()) {
			const sol::protected_function fn = handler->second;
			safeCall(fn, m_errors, name + " " + type, args...);
		}
	}
}

// Login and logout events fire for every player.
void ScriptEngine::onLogin(Player& p)
{
	if (!m_impl) {
		return;
	}
	std::vector<std::pair<std::string, sol::protected_function>> handlers;
	for (const auto& [name, types] : m_impl->creatureEvents) {
		if (auto it = types.find("login"); it != types.end()) {
			handlers.emplace_back(name, it->second);
		}
	}
	for (const auto& [name, fn] : handlers) {
		safeCall(fn, m_errors, name + " login", LuaCreature{p.id()});
	}
}

void ScriptEngine::onLogout(Player& p)
{
	if (!m_impl) {
		return;
	}
	std::vector<std::pair<std::string, sol::protected_function>> handlers;
	for (const auto& [name, types] : m_impl->creatureEvents) {
		if (auto it = types.find("logout"); it != types.end()) {
			handlers.emplace_back(name, it->second);
		}
	}
	for (const auto& [name, fn] : handlers) {
		safeCall(fn, m_errors, name + " logout", LuaCreature{p.id()});
	}
}

void ScriptEngine::onMove(Player& p, const Position& from, const Position& to)
{
	if (m_impl) {
		fireCreatureEvent(p, "move", LuaCreature{p.id()}, posToLua(m_impl->lua, from), posToLua(m_impl->lua, to));
	}
}

void ScriptEngine::onThink(Creature& c, int intervalMs)
{
	fireCreatureEvent(c, "think", LuaCreature{c.id()}, intervalMs);
}

int ScriptEngine::onHealthChange(Creature& c, Creature* attacker, int delta)
{
	if (!m_impl || c.events.empty()) {
		return delta;
	}
	const std::vector<std::string> names = c.events;
	for (const std::string& name : names) {
		const auto event = m_impl->creatureEvents.find(name);
		if (event == m_impl->creatureEvents.end()) {
			continue;
		}
		const auto handler = event->second.find("healthchange");
		if (handler == event->second.end()) {
			continue;
		}
		const sol::protected_function fn = handler->second;
		auto r = safeCall(fn, m_errors, name + " healthchange", LuaCreature{c.id()},
		                  creatureOrNil(m_impl->lua, attacker), delta);
		if (r.valid() && r.get_type() == sol::type::number) {
			delta = std::clamp(r.get<int>(), -1000000, 1000000);
		}
	}
	return delta;
}

void ScriptEngine::onAdvance(Player& p, int oldLevel, int newLevel)
{
	fireCreatureEvent(p, "advance", LuaCreature{p.id()}, oldLevel, newLevel);
}

void ScriptEngine::onDeath(Creature& c, Creature* killer, uint16_t corpseId, const Position& pos)
{
	if (m_impl) {
		fireCreatureEvent(c, "death", LuaCreature{c.id()}, creatureOrNil(m_impl->lua, killer), corpseId,
		                  posToLua(m_impl->lua, pos));
	}
}

void ScriptEngine::onKill(Creature& killer, Creature& target)
{
	fireCreatureEvent(killer, "kill", LuaCreature{killer.id()}, LuaCreature{target.id()});
}

// ------------------------------------------------------------------ event callbacks

bool ScriptEngine::callbackTransition(Player& p, const Transition& t, const Position& from)
{
	if (!m_impl || !m_impl->callbacks.contains("onTransition")) {
		return true;
	}
	auto& lua = m_impl->lua;
	const sol::table info = lua.create_table_with("type", transitionTypeName(t.type), "dest", posToLua(lua, t.dest),
	                                              "from", posToLua(lua, from));
	const auto handlers = m_impl->callbacks["onTransition"];
	for (const auto& fn : handlers) {
		if (returnedBool(safeCall(fn, m_errors, "onTransition", LuaCreature{p.id()}, info), false)) {
			return false;
		}
	}
	return true;
}

std::string ScriptEngine::callbackLook(Player& p, const Item& item, const std::optional<Position>& pos,
                                       std::string description)
{
	if (!m_impl || !m_impl->callbacks.contains("onLook")) {
		return description;
	}
	auto& lua = m_impl->lua;
	const auto handlers = m_impl->callbacks["onLook"];
	for (const auto& fn : handlers) {
		auto r = safeCall(fn, m_errors, "onLook", LuaCreature{p.id()}, itemToLua(lua, m_game, item, pos),
		                  optionalPosToLua(lua, pos), description);
		if (r.valid() && r.get_type() == sol::type::string) {
			description = r.get<std::string>().substr(0, 1024);
		}
	}
	return description;
}

bool ScriptEngine::callbackMoveItem(Player& p, const Item& item, uint16_t count, const ItemLocation& from,
                                    const ItemLocation& to)
{
	if (!m_impl || !m_impl->callbacks.contains("onMoveItem")) {
		return true;
	}
	auto& lua = m_impl->lua;
	const auto handlers = m_impl->callbacks["onMoveItem"];
	for (const auto& fn : handlers) {
		if (returnedBool(safeCall(fn, m_errors, "onMoveItem", LuaCreature{p.id()}, itemToLua(lua, m_game, item), count,
		                          locationToLua(lua, from), locationToLua(lua, to)),
		                 false)) {
			return false;
		}
	}
	return true;
}

bool ScriptEngine::callbackEquip(Player& p, const Item& item, EquipSlot slot)
{
	if (!m_impl || !m_impl->callbacks.contains("onEquip")) {
		return true;
	}
	const auto handlers = m_impl->callbacks["onEquip"];
	for (const auto& fn : handlers) {
		if (returnedBool(safeCall(fn, m_errors, "onEquip", LuaCreature{p.id()}, itemToLua(m_impl->lua, m_game, item),
		                          equipSlotName(slot)),
		                 false)) {
			return false;
		}
	}
	return true;
}

bool ScriptEngine::callbackDeEquip(Player& p, const Item& item, EquipSlot slot)
{
	if (!m_impl || !m_impl->callbacks.contains("onDeEquip")) {
		return true;
	}
	const auto handlers = m_impl->callbacks["onDeEquip"];
	for (const auto& fn : handlers) {
		if (returnedBool(safeCall(fn, m_errors, "onDeEquip", LuaCreature{p.id()}, itemToLua(m_impl->lua, m_game, item),
		                          equipSlotName(slot)),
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
	for (const auto& fn : handlers) {
		if (returnedBool(safeCall(fn, m_errors, "onTargetCombat", LuaCreature{attacker.id()}, LuaCreature{target.id()}),
		                 false)) {
			return false;
		}
	}
	return true;
}

uint64_t ScriptEngine::callbackGainExperience(Player& p, Creature* source, uint64_t amount)
{
	if (!m_impl || !m_impl->callbacks.contains("onGainExperience")) {
		return amount;
	}
	const auto handlers = m_impl->callbacks["onGainExperience"];
	for (const auto& fn : handlers) {
		auto r = safeCall(fn, m_errors, "onGainExperience", LuaCreature{p.id()}, creatureOrNil(m_impl->lua, source),
		                  int64_t(amount));
		if (r.valid() && r.get_type() == sol::type::number) {
			amount = uint64_t(std::max<int64_t>(0, r.get<int64_t>()));
		}
	}
	return amount;
}

// ------------------------------------------------------------------ actions, move events, talk actions

bool ScriptEngine::onUse(Player& p, const Item& item, const std::optional<Position>& pos, const ItemLocation& location)
{
	if (!m_impl) {
		return false;
	}
	sol::protected_function fn;
	if (auto it = m_impl->useByActionId.find(item.actionId); item.actionId && it != m_impl->useByActionId.end()) {
		fn = it->second;
	} else if (auto byItem = m_impl->useByItemId.find(item.typeId); byItem != m_impl->useByItemId.end()) {
		fn = byItem->second;
	} else {
		return false;
	}
	auto& lua = m_impl->lua;
	auto r = safeCall(fn, m_errors, "onUse", LuaCreature{p.id()}, itemToLua(lua, m_game, item, pos, &location),
	                  optionalPosToLua(lua, pos));
	return !returnedBool(r, false); // handled unless the script explicitly returns false
}

bool ScriptEngine::hasStepIn(const Item& item) const
{
	return m_impl && ((item.actionId && m_impl->stepInByActionId.contains(item.actionId)) ||
	                  m_impl->stepInByItemId.contains(item.typeId));
}

void ScriptEngine::onStepIn(Creature& c, const Item& item, const Position& pos)
{
	if (!m_impl) {
		return;
	}
	sol::protected_function fn;
	if (auto it = m_impl->stepInByActionId.find(item.actionId); item.actionId && it != m_impl->stepInByActionId.end()) {
		fn = it->second;
	} else if (auto byItem = m_impl->stepInByItemId.find(item.typeId); byItem != m_impl->stepInByItemId.end()) {
		fn = byItem->second;
	} else {
		return;
	}
	safeCall(fn, m_errors, "onStepIn", LuaCreature{c.id()}, itemToLua(m_impl->lua, m_game, item, pos),
	         posToLua(m_impl->lua, pos));
}

// "!words" or "!words param": the talk action takes the text unless it returns false.
bool ScriptEngine::onSay(Player& p, const std::string& text)
{
	if (!m_impl) {
		return false;
	}
	const auto actions = m_impl->talkActions;
	for (const auto& [words, fn] : actions) {
		if (text != words &&
		    !(text.size() > words.size() && text.compare(0, words.size(), words) == 0 && text[words.size()] == ' ')) {
			continue;
		}
		const std::string param = text.size() > words.size() ? text.substr(words.size() + 1) : std::string();
		return !returnedBool(safeCall(fn, m_errors, "talk action " + words, LuaCreature{p.id()}, words, param), false);
	}
	return false;
}

// ------------------------------------------------------------------ npcs

void ScriptEngine::onNpcThink(Npc& npc)
{
	if (!m_impl) {
		return;
	}
	const auto it = m_impl->npcs.find(npc.id());
	if (it == m_impl->npcs.end() || !it->second.think.valid()) {
		return;
	}
	const auto fn = it->second.think;
	safeCall(fn, m_errors, "npc onThink", LuaCreature{npc.id()});
}

void ScriptEngine::onNpcHear(Npc& npc, Player& p, const std::string& text)
{
	if (!m_impl) {
		return;
	}
	const auto it = m_impl->npcs.find(npc.id());
	if (it == m_impl->npcs.end() || !it->second.hear.valid()) {
		return;
	}
	const auto fn = it->second.hear;
	safeCall(fn, m_errors, "npc onHear", LuaCreature{npc.id()}, LuaCreature{p.id()}, text);
}

void ScriptEngine::onNpcRemoved(uint32_t npcId)
{
	if (m_impl) {
		m_impl->npcs.erase(npcId);
	}
}

void ScriptEngine::runScheduledEvent(Scheduler::TaskId taskId)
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
