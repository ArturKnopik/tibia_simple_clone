#pragma once
#include "Accounts.h"
#include "Assets/Assets.h"
#include "Config.h"
#include "Core/Scheduler.h"
#include "Creature.h"
#include "Item/ItemType.h"
#include "Map/Map.h"

#include <boost/asio.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace g2d {

class ScriptEngine;

// The one world map of the server. Loaded by Game::init; every creature and item lives on it.
extern Map g_map;

// A spawn: an area that keeps some monsters of one or more types alive (registered by Lua/world/spawns.lua).
struct Spawn
{
	struct Entry
	{
		std::string monster;
		int count = 1;
		std::vector<uint32_t> alive;
	};
	Position center;
	int radius = 3;
	int respawnSec = 30;
	std::vector<Entry> monsters;
	std::chrono::steady_clock::time_point nextSpawnAt{};
};

// Authoritative game state. All methods must be called on the game executor (the io_context thread).
class Game
{
public:
	using Clock = std::chrono::steady_clock;

	Game(boost::asio::io_context& io, ServerConfig config);
	~Game();

	bool init(std::string& error);
	void start();    // begins the tick loop
	void shutdown(); // saves and disconnects all players

	// --- sessions / accounts
	bool claimAccount(const std::string& login);
	void releaseAccount(const std::string& login);
	Player* enterWorld(std::shared_ptr<ClientSink> sink, const Account& account, std::string& error);
	void leaveWorld(uint32_t playerId);

	// --- player requests (validated)
	void playerWalk(uint32_t playerId, Direction dir);
	void playerTurn(uint32_t playerId, Direction dir);
	void playerUse(uint32_t playerId, const Position& pos);
	void playerSay(uint32_t playerId, const std::string& text);
	void playerAttack(uint32_t playerId, uint32_t targetId);
	// Drag & drop between the world, the inventory and the equipment; count 0 = the whole stack.
	void playerMoveItem(uint32_t playerId, const ItemLocation& from, const ItemLocation& to, uint16_t count);
	// Right click on an inventory or equipment slot: item script, else equip / unequip, else look.
	void playerUseItem(uint32_t playerId, const ItemLocation& location);

	// --- authoritative world operations (also exposed to Lua)
	bool walkCreature(Creature& c, Direction dir);
	bool teleportCreature(Creature& c, const Position& dest);
	void turnCreature(Creature& c, Direction dir);
	void creatureSay(Creature& c, const std::string& text);
	Npc* createNpc(const std::string& name, uint16_t outfit, const Position& pos);
	void removeNpc(uint32_t id);
	Monster* createMonster(const std::string& typeName, const Position& pos);
	void removeCreature(uint32_t id); // NPCs and monsters
	// Damage (delta < 0) or heal; source may be null (scripts, environment). Handles death.
	void changeHealth(Creature& c, Creature* source, int delta);
	void addExperience(Player& p, uint64_t amount, Creature* source = nullptr);
	static uint64_t experienceForLevel(int level);
	static int maxHealthForLevel(int level) { return 100 + 15 * (level - 1); }
	bool isProtectionZone(const Position& pos) const;
	bool hasLineOfSight(const Position& a, const Position& b) const;
	// Adds an item to a tile, merging stackable items into existing stacks (max from items.json).
	bool addItem(const Position& pos, const Item& item);
	// Removes `count` items of a type from the top-most stacks; false when the tile had none.
	bool removeItem(const Position& pos, uint16_t typeId, uint16_t count = 1);
	void sendEffect(const Position& pos, std::optional<EffectId> effect);
	// Missile from `from` to `to`, sent to everyone who sees either end.
	void sendDistanceEffect(const Position& from, const Position& to, MissileId missile);
	void sendTextMessage(Player& p, const std::string& text, MessageType type = MessageType::Status);
	void broadcast(const std::string& text);

	// --- player items (Lua)
	// Puts items into the inventory; what does not fit is dropped at the player's feet. Returns the count placed.
	uint16_t giveItem(Player& p, const Item& item);
	// Removes `count` items of a type from the inventory (any slots); false (and nothing removed) when too few.
	bool takeItem(Player& p, uint16_t typeId, uint16_t count);
	uint32_t itemCount(const Player& p, uint16_t typeId) const;
	bool removeInventoryItem(Player& p, uint8_t slot, uint16_t count);
	void recalculateStats(Player& p); // equipment bonuses, max health and walking speed

	// --- data registered by scripts at startup
	bool registerMonsterType(MonsterType type, std::string& error);
	const MonsterType* monsterType(const std::string& name) const;
	void addSpawn(Spawn spawn) { m_spawns.push_back(std::move(spawn)); }
	const std::vector<Spawn>& spawns() const { return m_spawns; }
	void clearScriptData(); // monster types, spawns, item attributes (before a script reload)
	ItemTypes& mutableItems() { return m_items; }

	Creature* getCreature(uint32_t id);
	Player* getPlayer(uint32_t id);
	Player* getPlayerByName(const std::string& name);
	std::vector<Player*> players();
	std::vector<uint32_t> npcIds() const;
	std::vector<uint32_t> monsterIds() const;
	Map& map() { return g_map; }
	const ItemTypes& items() const { return m_items; }
	const Assets& assets() const { return m_assets; }
	const ServerConfig& config() const { return m_config; }
	ScriptEngine& scripts() { return *m_scripts; }
	bool reloadScripts();
	Clock::time_point now() const { return Clock::now(); }
	// Delayed, cancellable tasks run by the game tick (corpse decay, Lua addEvent, ...).
	Scheduler& scheduler() { return m_scheduler; }
	std::vector<Player*> spectators(const Position& pos);
	std::optional<Position> findFreePosition(const Position& around, int radius);

	void savePlayer(const Player& p);

private:
	// Effect ids of ServerConfig::effects, resolved against the assets at startup.
	struct Effects
	{
		std::optional<EffectId> login, logout, teleportFrom, teleportTo, hit, block, death, levelUp;
	};

	void scheduleTick();
	using TimePoint = Clock::time_point;
	void tick();
	void processFloorSteps(TimePoint t);
	void processPendingWalks(TimePoint t);
	void updateChunks(TimePoint t);
	void thinkMonsters(TimePoint t);
	void thinkNpcs(TimePoint t);
	void thinkCreatureEvents(TimePoint t);
	bool isSeenByAnyPlayer(const Creature& c);
	bool loadWorldMap(std::string& error);
	void resolveEffects();
	std::unique_ptr<Player> createPlayer(std::shared_ptr<ClientSink> sink, const Account& account);
	std::optional<Position> findEnterPosition(Player& p);
	void placeCreature(Creature& c, const Position& pos);
	void announceEnterWorld(Player& p);
	enum class MoveKind
	{
		Step,
		FloorStep,
		Teleport
	};
	void moveCreature(Creature& c, const Position& newPos, MoveKind kind);
	void relocate(Creature& c, const Position& newPos);
	void sendCreatureMove(Player& to, const Creature& c, const Position& from);
	std::vector<Player*> stepSpectators(const Position& from, const Position& to);
	void announceStep(Creature& c, const Position& oldPos, MoveKind kind);
	void announceOwnStep(Player& p, const Position& oldPos, MoveKind kind);
	void announceTeleport(Creature& c, const Position& oldPos, const std::vector<Player*>& oldSpecs);
	void sendTeleportedMap(Player& p, const Position& oldPos);
	void afterStep(Creature& c, const Position& from);
	// deferred: floor steps wait until the current walk animation has finished
	bool performTransition(Player& p, const Transition& t, const Position& from, bool deferred);
	bool floorStep(Creature& c, const Position& dest);
	std::string lookText(Player& p, const Item& item, const std::optional<Position>& pos);
	// --- monsters and combat (Combat.cpp)
	void monsterThink(Monster& m, Clock::time_point t);
	bool returnHomeIfTooFar(Monster& m);
	void dropLostTarget(Monster& m);
	Player* findMonsterTarget(Monster& m);
	void chaseAndAttack(Monster& m, Player& target, Clock::time_point t);
	void playerCombat(Player& p, Clock::time_point t);
	bool stepToward(Monster& m, const Creature& target);
	void wander(Monster& m);
	bool canReachToAttack(const Creature& a, const Creature& t, int range) const;
	bool canTarget(Creature& attacker, Creature& target);
	void doAttack(Creature& attacker, Creature& target);
	int attackDamage(Creature& attacker);
	void creatureDied(Creature& c, Creature* killer);
	void playerDied(Player& p, Creature* killer);
	void clearTargetsOn(uint32_t id);
	void setAttackTarget(Creature& c, uint32_t targetId);
	void sendPlayerStats(Player& p);
	void sendCreatureHealth(Creature& c);
	void sendAnimatedText(const Position& pos, TextColor color, const std::string& text);
	void updateSpawns(Clock::time_point t);
	std::optional<Position> spawnPosition(const Spawn& spawn, bool initial);
	int random(int lo, int hi);
	// --- items (GameItems.cpp)
	void sendInventory(Player& p);
	void sendInventorySlot(Player& p, size_t slot);
	void sendEquipment(Player& p);
	void sendEquipmentSlot(Player& p, EquipSlot slot);
	void moveInventoryItem(Player& p, uint8_t from, uint8_t to, uint16_t count);
	void pickUpItem(Player& p, const ItemLocation& from, uint8_t toSlot, uint16_t count);
	void dropItem(Player& p, uint8_t fromSlot, const Position& to, uint16_t count);
	void moveWorldItem(Player& p, const ItemLocation& from, const Position& to, uint16_t count);
	void equipItem(Player& p, const ItemLocation& from, EquipSlot slot);
	void unequipItem(Player& p, EquipSlot slot, const ItemLocation& to);
	bool canEquip(Player& p, const Item& item, EquipSlot slot, bool tellPlayer);
	void equipmentChanged(Player& p, EquipSlot slot); // stats + client updates
	// Into `preferred` when it fits there, else into any stack or free slot. Returns how many did not fit.
	uint16_t putIntoInventory(Player& p, const Item& item, std::optional<uint8_t> preferred);
	// The item a move would take from `from` (no messages), for the onMoveItem callbacks.
	std::optional<Item> peekItem(Player& p, const ItemLocation& from);
	// Index of the top-most movable item of a tile the player may take (nullopt with a message to the player).
	std::optional<size_t> takeableItemIndex(Player& p, const ItemLocation& from);
	bool canThrowTo(Player& p, const Position& to);
	// --- map streaming
	void sendFullMap(Player& p, ServerOp op);
	void sendMapSlice(Player& p, Direction dir);
	void sendTileUpdate(const Position& pos);
	void sendCreatureAdd(Player& to, const Creature& c);
	void sendCreatureRemove(Player& to, const Creature& c);
	// --- characters (PlayerSave.cpp)
	bool loadPlayer(Player& p);
	void giveStarterItems(Player& p);
	std::function<const CreatureInfo*(uint32_t)> creatureLookup();

	boost::asio::io_context& m_ioContext;
	boost::asio::steady_timer m_tickTimer;
	ServerConfig m_config;
	ItemTypes m_items;
	Assets m_assets;
	Effects m_effects;
	Scheduler m_scheduler; // declared before m_scripts: the script engine cancels its tasks on destruction
	std::unordered_map<uint32_t, std::unique_ptr<Creature>> m_creatures;
	std::unordered_set<std::string> m_onlineAccounts;
	std::unique_ptr<ScriptEngine> m_scripts;
	uint32_t m_nextPlayerId = 0x10000000;
	uint32_t m_nextNpcId = 0x40000000;
	uint32_t m_nextMonsterId = 0x60000000;
	std::mt19937 m_random{std::random_device{}()};
	std::unordered_map<std::string, std::shared_ptr<const MonsterType>> m_monsterTypes; // key: lower-case name
	std::vector<Spawn> m_spawns;
	Clock::time_point m_nextSpawnCheck{};
	bool m_running = false;
};

} // namespace g2d
