#pragma once
#include "Accounts.h"
#include "Assets/Assets.h"
#include "Config.h"
#include "Core/TaskDispatcher.h"
#include "Creature.h"
#include "Item/ItemType.h"
#include "ItemDecay.h"
#include "Map/Map.h"
#include "Spell.h"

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
	int respawnSeconds = 30;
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
	// One game tick (walks, combat, monsters, spawns, scripts, dispatcher). Normally run by the tick timer
	// every TICK_DURATION; public so benchmarks can drive it directly.
	void tick();
	static constexpr std::chrono::milliseconds TICK_DURATION{50};

	// --- sessions / accounts
	bool claimAccount(const std::string& login);
	void releaseAccount(const std::string& login);
	Player* enterWorld(std::shared_ptr<ClientSink> sink, const Account& account, std::string& error);
	void leaveWorld(uint32_t playerId);

	// --- player requests (validated)
	void playerWalk(uint32_t playerId, Direction direction);
	void playerTurn(uint32_t playerId, Direction direction);
	void playerUse(uint32_t playerId, const Position& position);
	void playerSay(uint32_t playerId, const std::string& text);
	void playerAttack(uint32_t playerId, uint32_t targetId);
	// Drag & drop between the world, the inventory and the equipment; count 0 = the whole stack.
	void playerMoveItem(uint32_t playerId, const ItemLocation& from, const ItemLocation& to, uint16_t count);
	// Right click on an inventory or equipment slot: item script, else equip / unequip, else look.
	void playerUseItem(uint32_t playerId, const ItemLocation& location);

	// --- authoritative world operations (also exposed to Lua)
	bool walkCreature(Creature& creature, Direction direction);
	bool teleportCreature(Creature& creature, const Position& destination);
	void turnCreature(Creature& creature, Direction direction);
	void creatureSay(Creature& creature, const std::string& text);
	Npc* createNpc(const std::string& name, uint16_t outfit, const Position& position);
	void removeNpc(uint32_t id);
	Monster* createMonster(const std::string& typeName, const Position& position);
	void removeCreature(uint32_t id); // NPCs and monsters
	// Damage (delta < 0) or heal; source may be null (scripts, environment). Handles death.
	void changeHealth(Creature& creature, Creature* source, int delta);
	void changeMana(Player& player, int delta); // clamped to 0..maxMana, keeps regeneration armed
	// Casts a Lua-registered spell: checks level, cooldown, mana and the target, then damages the area.
	void castSpell(Player& player, const Spell& spell);
	void addExperience(Player& player, uint64_t amount, Creature* source = nullptr);
	static uint64_t experienceForLevel(int level);
	static int maxHealthForLevel(int level) { return 100 + 15 * (level - 1); }
	static int maxManaForLevel(int level) { return 100 + 20 * (level - 1); }
	bool isProtectionZone(const Position& position) const;
	bool hasLineOfSight(const Position& from, const Position& to) const;
	// Adds an item to a tile, merging stackable items into existing stacks (max from the item definitions).
	// An item of a decaying type starts (or keeps) decaying there.
	bool addItem(const Position& position, const Item& item);
	// Removes `count` items of a type from the top-most stacks; false when the tile had none.
	bool removeItem(const Position& position, uint16_t typeId, uint16_t count = 1);
	void sendEffect(const Position& position, std::optional<EffectId> effect);
	// Missile from `from` to `to`, sent to everyone who sees either end.
	void sendDistanceEffect(const Position& from, const Position& to, MissileId missile);
	void sendTextMessage(Player& player, const std::string& text, MessageType type = MessageType::Status);
	void broadcast(const std::string& text);

	// --- player items (Lua)
	// Puts items into the inventory; what does not fit is dropped at the player's feet. Returns the count placed.
	uint16_t giveItem(Player& player, const Item& item);
	// Removes `count` items of a type from the inventory (any slots); false (and nothing removed) when too few.
	bool takeItem(Player& player, uint16_t typeId, uint16_t count);
	uint32_t itemCount(const Player& player, uint16_t typeId) const;
	bool removeInventoryItem(Player& player, uint8_t slot, uint16_t count);
	void recalculateStats(Player& player); // equipment bonuses, max health / mana and walking speed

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
	// Delayed, recurring and cancellable tasks run by the game tick (combat timers, item decay,
	// Lua addEvent, ...). Every timed piece of the game goes through this queue.
	TaskDispatcher& dispatcher() { return m_dispatcher; }
	const ItemDecay& itemDecay() const { return m_decay; }
	std::vector<Player*> spectators(const Position& position);
	std::optional<Position> findFreePosition(const Position& around, int radius);

	void savePlayer(const Player& player);

private:
	// Effect ids of ServerConfig::effects, resolved against the assets at startup.
	struct Effects
	{
		std::optional<EffectId> login, logout, teleportFrom, teleportTo, hit, block, death, levelUp;
	};

	void scheduleTick();
	using TimePoint = Clock::time_point;
	void registerTickTasks(TimePoint now);
	void processFloorSteps(TimePoint now);
	void processPendingWalks(TimePoint now);
	void updateChunks(TimePoint now);
	void thinkMonsters(TimePoint now);
	void thinkNpcs(TimePoint now);
	void thinkCreatureEvents(TimePoint now);
	bool isSeenByAnyPlayer(const Creature& creature);
	bool loadWorldMap(std::string& error);
	void resolveEffects();
	std::unique_ptr<Player> createPlayer(std::shared_ptr<ClientSink> sink, const Account& account);
	std::optional<Position> findEnterPosition(Player& player);
	void placeCreature(Creature& creature, const Position& position);
	void announceEnterWorld(Player& player);
	enum class MoveKind
	{
		Step,
		FloorStep,
		Instant, // new position at once: no walk animation and no teleport effects (ladders)
		Teleport
	};
	void moveCreature(Creature& creature, const Position& newPosition, MoveKind kind);
	void relocate(Creature& creature, const Position& newPosition);
	void sendCreatureMove(Player& to, const Creature& creature, const Position& from, MoveKind kind);
	std::vector<Player*> stepSpectators(const Position& from, const Position& to);
	void announceStep(Creature& creature, const Position& oldPosition, MoveKind kind);
	void announceOwnStep(Player& player, const Position& oldPosition, MoveKind kind);
	void announceTeleport(Creature& creature, const Position& oldPosition, const std::vector<Player*>& oldSpectators);
	void sendTeleportedMap(Player& player, const Position& oldPosition);
	void afterStep(Creature& creature, const Position& from);
	// deferred: floor steps wait until the current walk animation has finished
	bool performTransition(Player& player, const Transition& transition, const Position& from, bool deferred);
	// instant: moved at once, without the walk animation across floors (ladders)
	bool floorStep(Creature& creature, const Position& destination, bool instant = false);
	std::string lookText(Player& player, const Item& item, const std::optional<Position>& position);
	// --- monsters and combat (Combat.cpp)
	void monsterThink(Monster& monster, Clock::time_point now);
	bool returnHomeIfTooFar(Monster& monster);
	void dropLostTarget(Monster& monster);
	Player* findMonsterTarget(Monster& monster);
	void chaseAndAttack(Monster& monster, Player& target, Clock::time_point now);
	// Player auto-attacks are dispatcher tasks armed only while a target is set; monsters attack
	// from their own think cycle. Regeneration works the same way for wounded players only.
	void scheduleAttack(Player& player, Clock::time_point now);
	void fireAttack(uint32_t playerId);
	void scheduleRegen(Player& player, Clock::time_point now);
	void regenerate(uint32_t playerId);
	void cancelAttackTask(Player& player);
	void cancelRegenTask(Player& player);
	bool stepToward(Monster& monster, const Creature& target);
	void wander(Monster& monster);
	bool canReachToAttack(const Creature& attacker, const Creature& target, int range) const;
	bool canTarget(Creature& attacker, Creature& target);
	void doAttack(Creature& attacker, Creature& target);
	int attackDamage(Creature& attacker);
	void creatureDied(Creature& creature, Creature* killer);
	void playerDied(Player& player, Creature* killer);
	void clearTargetsOn(uint32_t id);
	// After `moved` changed position: players attacking it that lost sight of it (and its own target) lose them.
	void loseTargetsOutOfSight(Creature& moved, const std::vector<Player*>& oldSpectators);
	void targetLost(Player& player);
	void setAttackTarget(Creature& creature, uint32_t targetId);
	void sendPlayerStats(Player& player);
	void sendCreatureHealth(Creature& creature);
	void sendAnimatedText(const Position& position, TextColor color, const std::string& text);
	void updateSpawns(Clock::time_point now);
	std::optional<Position> spawnPosition(const Spawn& spawn, bool initial);
	int random(int minimum, int maximum);
	// --- items (GameItems.cpp)
	void sendInventory(Player& player);
	void sendInventorySlot(Player& player, size_t slot);
	void sendEquipment(Player& player);
	void sendEquipmentSlot(Player& player, EquipSlot slot);
	void moveInventoryItem(Player& player, uint8_t from, uint8_t to, uint16_t count);
	void pickUpItem(Player& player, const ItemLocation& from, uint8_t toSlot, uint16_t count);
	void dropItem(Player& player, uint8_t fromSlot, const Position& to, uint16_t count);
	void moveWorldItem(Player& player, const ItemLocation& from, const Position& to, uint16_t count);
	void equipItem(Player& player, const ItemLocation& from, EquipSlot slot);
	void unequipItem(Player& player, EquipSlot slot, const ItemLocation& to);
	bool canEquip(Player& player, const Item& item, EquipSlot slot, bool tellPlayer);
	void equipmentChanged(Player& player, EquipSlot slot); // stats + client updates
	// Into `preferred` when it fits there, else into any stack or free slot. Returns how many did not fit.
	uint16_t putIntoInventory(Player& player, const Item& item, std::optional<uint8_t> preferred);
	// The item a move would take from `from` (no messages), for the onMoveItem callbacks.
	std::optional<Item> peekItem(Player& player, const ItemLocation& from);
	// Index of the top-most movable item of a tile the player may take (nullopt with a message to the player).
	std::optional<size_t> takeableItemIndex(Player& player, const ItemLocation& from);
	bool canThrowTo(Player& player, const Position& to);
	// --- map streaming
	void sendFullMap(Player& player, ServerOp operation);
	void sendMapSlice(Player& player, Direction direction);
	void sendTileUpdate(const Position& position);
	void sendCreatureAdd(Player& to, const Creature& creature);
	void sendCreatureRemove(Player& to, const Creature& creature);
	// --- characters (PlayerSave.cpp)
	bool loadPlayer(Player& player);
	// --- item decay (GameItems.cpp)
	// Places an item on a tile (stacking like addItem, without sending) and starts or follows its decay.
	bool placeItemOnTile(const Position& position, Item item);
	void trackCarriedItem(Player& player, Item& item); // the item is now in the player's inventory / equipment
	void startCarriedDecay(Player& player);            // after loading: resumes the decay of everything carried
	void pauseCarriedDecay(Player& player);            // before leaving: keeps the time left in the items
	void onItemDecayed(uint32_t decayId, const DecayHolder& holder);
	// What a decayed instance turns into: the same instance with the type `decayTo`, or nothing (removed).
	std::optional<Item> decayedForm(const Item& item) const;
	void giveStarterItems(Player& player);
	// Map data for `viewer`: creatures it knows are written as their id, the others in full (then known).
	CreatureEncoder creatureEncoder(Player& viewer);
	void writeCreatureFor(NetworkMessage& outgoingMessage, Player& viewer, const CreatureInfo& creature);

	boost::asio::io_context& m_ioContext;
	boost::asio::steady_timer m_tickTimer;
	ServerConfig m_config;
	Assets m_assets;                     // every asset definition (Data/assets.json and the files it lists)
	ItemTypes& m_items = m_assets.items; // shorthand for the item definitions
	Effects m_effects;
	TaskDispatcher m_dispatcher; // declared before m_scripts: the script engine cancels its tasks on destruction
	ItemDecay m_decay{m_dispatcher, m_items,
	                  [this](uint32_t decayId, const DecayHolder& holder) { onItemDecayed(decayId, holder); }};
	std::unordered_map<uint32_t, std::unique_ptr<Creature>> m_creatures;
	std::unordered_set<std::string> m_onlineAccounts;
	std::unique_ptr<ScriptEngine> m_scripts;
	uint32_t m_nextPlayerId = 0x10000000;
	uint32_t m_nextNpcId = 0x40000000;
	uint32_t m_nextMonsterId = 0x60000000;
	std::mt19937 m_random{std::random_device{}()};
	std::unordered_map<std::string, std::shared_ptr<const MonsterType>> m_monsterTypes; // key: lower-case name
	std::vector<Spawn> m_spawns;
	bool m_running = false;
};

} // namespace g2d
