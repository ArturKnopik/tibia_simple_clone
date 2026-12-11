#pragma once
#include "Core/Position.h"
#include "Core/TaskDispatcher.h"
#include "Item/Equipment.h"
#include "Item/Item.h"
#include "Protocol/Protocol.h"
#include "Spell.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

namespace g2d {

class Game;
class Creature;
class Player;
class Npc;

// LuaJIT scripting layer (sol2). Scripts only reach the world through validated Game methods
// and hold creatures as id handles, so a stale reference can never touch freed memory.
//
// Everything that is not an asset is defined by the scripts at startup (see Lua/lib/core.lua for the Lua side):
//  - item attributes (ItemType), monster types (MonsterType), spawns (Spawn), NPCs;
//  - CreatureEvent: named handlers (login, logout, move, think, healthchange, advance, death, kill). Login and logout
//    fire for every player; the others only for creatures that registered the event (creature:registerEvent(name)),
//    which a script may do at any time, e.g. on login;
//  - GlobalEvent (startup, shutdown, think with an interval), TalkAction (chat commands),
//    Spell (incantations with mana, cooldown, damage and an area), Action (use, by item id or action id),
//    MoveEvent (step in, by item id or action id);
//  - EventCallback: hooks the engine asks before / while doing something (look, move item, equip, combat,
//    experience, transitions); their return value changes what the engine does.
class ScriptEngine
{
public:
	using Clock = std::chrono::steady_clock;

	explicit ScriptEngine(Game& game);
	~ScriptEngine();

	// Runs Lua/lib, items, monsters, events, scripts and world (each directory in name order). Errors are logged.
	bool load(const std::filesystem::path& luaDirectory);
	bool reload();
	size_t errorCount() const { return m_errors; }

	// --- global events
	void onStartup();
	void onShutdown();
	void onGlobalThink(Clock::time_point now); // runs the "think" global events that are due

	// --- creature events
	void onLogin(Player& player);
	void onLogout(Player& player);
	void onMove(Player& player, const Position& from, const Position& to);
	void onThink(Creature& creature, int intervalMilliseconds);
	int onHealthChange(Creature& creature, Creature* attacker, int delta); // returns the (possibly changed) delta
	void onAdvance(Player& player, int oldLevel, int newLevel);
	void onDeath(Creature& creature, Creature* killer, uint16_t corpseId, const Position& position);
	void onKill(Creature& killer, Creature& target);
	bool hasCreatureEvent(const std::string& name) const;

	// --- event callbacks
	bool callbackTransition(Player& player, const Transition& transition, const Position& from); // false = cancel
	std::string callbackLook(Player& player, const Item& item, const std::optional<Position>& position,
	                         std::string description);
	bool callbackMoveItem(Player& player, const Item& item, uint16_t count, const ItemLocation& from,
	                      const ItemLocation& to);
	bool callbackEquip(Player& player, const Item& item, EquipSlot slot);   // false = refuse
	bool callbackDeEquip(Player& player, const Item& item, EquipSlot slot); // false = refuse
	bool callbackTargetCombat(Creature& attacker, Creature& target);        // false = no attack
	uint64_t callbackGainExperience(Player& player, Creature* source, uint64_t amount);

	// --- actions, move events, talk actions
	// An Action for the item's action id, else for its type. `pos` is set for world items. true = handled.
	bool onUse(Player& player, const Item& item, const std::optional<Position>& position, const ItemLocation& location);
	void onStepIn(Creature& creature, const Item& item, const Position& position);
	bool hasStepIn(const Item& item) const;
	bool onSay(Player& player, const std::string& text); // true = a talk action took the text
	// Spell registered by Lua for these words (case-insensitive), or null. Cast through Game::castSpell.
	const Spell* findSpell(const std::string& words) const;

	// --- npcs
	void onNpcThink(Npc& npc);
	void onNpcHear(Npc& npc, Player& player, const std::string& text);
	void onNpcRemoved(uint32_t npcId);

	// Executes a chunk of Lua (console / tests). Returns false and sets error on failure.
	bool runString(const std::string& code, std::string& error);

private:
	struct Impl;

	void runScheduledEvent(TaskDispatcher::TaskId taskId); // body of a Lua addEvent task

	// --- setup
	void openSandbox();
	void registerConstants();
	void registerCreatureApi();
	void registerScriptFunctions();
	void registerEngineApi();
	void registerGameApi();
	void registerNpcApi();
	size_t runScripts();
	size_t runDirectory(const std::filesystem::path& directory);
	void runFile(const std::filesystem::path& file);
	void clearHandlers();

	// Calls the handler of `type` of every creature event registered on `c`.
	template <class... Args>
	void fireCreatureEvent(Creature& creature, const char* type, Args&&... args);

	std::unique_ptr<Impl> m_impl;
	Game& m_game;
	size_t m_errors = 0;
	std::filesystem::path m_luaDirectory;
};

} // namespace g2d
