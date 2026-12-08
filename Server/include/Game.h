#pragma once
#include <boost/asio.hpp>
#include <chrono>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Accounts.h"
#include "Config.h"
#include "Creature.h"
#include "Item/ItemType.h"
#include "Map/Map.h"

namespace g2d {

class ScriptEngine;

enum class MessageType : uint8_t { Status = 0, Event = 1, Warning = 2, Look = 3 };
enum class Effect : uint8_t { Teleport = 0, Puff = 1, Hearts = 2, Blood = 3, Block = 4 };

// Authoritative game state. All methods must be called on the game executor (the io_context thread).
class Game {
public:
    using Clock = std::chrono::steady_clock;

    Game(boost::asio::io_context& io, ServerConfig config);
    ~Game();

    bool init(std::string& error);
    void start();     // begins the tick loop
    void shutdown();  // saves and disconnects all players

    // --- sessions / accounts
    bool claimAccount(const std::string& email);
    void releaseAccount(const std::string& email);
    Player* enterWorld(std::shared_ptr<ClientSink> sink, const Account& account, std::string& error);
    void leaveWorld(uint32_t playerId);

    // --- player requests (validated)
    void playerWalk(uint32_t playerId, Direction dir);
    void playerTurn(uint32_t playerId, Direction dir);
    void playerUse(uint32_t playerId, const Position& pos);
    void playerSay(uint32_t playerId, const std::string& text);
    void playerAttack(uint32_t playerId, uint32_t targetId);

    // --- authoritative world operations (also exposed to Lua)
    bool walkCreature(Creature& c, Direction dir);
    bool teleportCreature(Creature& c, const std::string& mapId, const Position& dest, bool effect = true);
    void turnCreature(Creature& c, Direction dir);
    void creatureSay(Creature& c, const std::string& text);
    Npc* createNpc(const std::string& name, uint16_t outfit, const std::string& mapId, const Position& pos);
    void removeNpc(uint32_t id);
    Monster* createMonster(const std::string& typeName, const std::string& mapId, const Position& pos);
    void removeCreature(uint32_t id);  // NPCs and monsters
    // Damage (delta < 0) or heal; source may be null (scripts, environment). Handles death.
    void changeHealth(Creature& c, Creature* source, int delta);
    void addExperience(Player& p, uint64_t amount);
    static uint64_t experienceForLevel(int level);
    static int maxHealthForLevel(int level) { return 100 + 15 * (level - 1); }
    const MonsterType* monsterType(const std::string& name) const;
    std::vector<uint32_t> monsterIds() const;
    bool isProtectionZone(const Map& map, const Position& pos) const;
    bool hasLineOfSight(const Map& map, const Position& a, const Position& b) const;
    bool addItem(const std::string& mapId, const Position& pos, const Item& item);
    bool removeItem(const std::string& mapId, const Position& pos, uint16_t typeId);
    void sendEffect(Map& map, const Position& pos, Effect effect);
    void sendTextMessage(Player& p, const std::string& text, MessageType type = MessageType::Status);
    void broadcast(const std::string& text);

    Creature* getCreature(uint32_t id);
    Player* getPlayer(uint32_t id);
    Player* getPlayerByName(const std::string& name);
    std::vector<Player*> players();
    std::vector<uint32_t> npcIds() const;
    Map* getMap(const std::string& id);
    const ItemTypes& items() const { return items_; }
    const ServerConfig& config() const { return config_; }
    ScriptEngine& scripts() { return *scripts_; }
    bool reloadScripts();
    Clock::time_point now() const { return Clock::now(); }
    std::vector<Player*> spectators(const Map& map, const Position& pos);
    std::optional<Position> findFreePosition(const Map& map, const Position& around, int radius);

    void savePlayer(const Player& p);

private:
    void scheduleTick();
    using TimePoint = Clock::time_point;
    void tick();
    void processFloorSteps(TimePoint t);
    void processPendingWalks(TimePoint t);
    void thinkMonsters(TimePoint t);
    void processDecays(TimePoint t);
    void thinkNpcs(TimePoint t);
    std::unique_ptr<Player> createPlayer(std::shared_ptr<ClientSink> sink, const Account& account);
    std::optional<Position> findEnterPosition(Player& p, Map*& map);
    void announceEnterWorld(Player& p);
    enum class MoveKind { Step, FloorStep, Teleport };
    void moveCreature(Creature& c, Map& newMap, const Position& newPos, MoveKind kind);
    void relocate(Creature& c, Map& newMap, const Position& newPos);
    void sendCreatureMove(Player& to, const Creature& c, const Position& from);
    std::vector<Player*> stepSpectators(Map& map, const Position& from, const Position& to);
    void announceStep(Creature& c, const Position& oldPos, MoveKind kind);
    void announceOwnStep(Player& p, const Position& oldPos, MoveKind kind);
    void announceTeleport(Creature& c, Map& oldMap, const Position& oldPos, const std::vector<Player*>& oldSpecs);
    void sendTeleportedMap(Player& p, const Map& oldMap, const Position& oldPos);
    void afterStep(Creature& c, const Position& from);
    // deferred: floor steps wait until the current walk animation has finished
    bool performTransition(Player& p, const Transition& t, const Position& from, bool deferred);
    bool floorStep(Creature& c, const Position& dest);
    bool loadMonsters(std::string& error);
    bool loadMonsterTypes(std::string& error);
    bool loadSpawns(std::string& error);
    void monsterThink(Monster& m, Clock::time_point t);
    void dropLostTarget(Monster& m);
    Player* findMonsterTarget(Monster& m);
    void chaseAndAttack(Monster& m, Player& target, Clock::time_point t);
    void playerCombat(Player& p, Clock::time_point t);
    bool stepToward(Monster& m, const Creature& target);
    void wander(Monster& m);
    bool canReachToAttack(const Creature& a, const Creature& t, int range) const;
    void doAttack(Creature& attacker, Creature& target);
    void creatureDied(Creature& c, Creature* killer);
    void playerDied(Player& p, Creature* killer);
    void clearTargetsOn(uint32_t id);
    void setAttackTarget(Creature& c, uint32_t targetId);
    void sendPlayerStats(Player& p);
    void sendCreatureHealth(Creature& c);
    void sendAnimatedText(Map& map, const Position& pos, TextColor color, const std::string& text);
    void updateSpawns(Clock::time_point t);
    int random(int lo, int hi);
    void sendFullMap(Player& p, ServerOp op);
    void sendMapSlice(Player& p, Direction dir);
    void sendTileUpdate(Map& map, const Position& pos);
    void sendCreatureAdd(Player& to, const Creature& c);
    void sendCreatureRemove(Player& to, const Creature& c);
    bool loadPlayer(Player& p, std::string& mapId);
    std::function<const CreatureInfo*(uint32_t)> creatureLookup();

    boost::asio::io_context& io_;
    boost::asio::steady_timer tickTimer_;
    ServerConfig config_;
    ItemTypes items_;
    std::unordered_map<std::string, std::unique_ptr<Map>> maps_;
    std::unordered_map<uint32_t, std::unique_ptr<Creature>> creatures_;
    std::unordered_set<std::string> onlineAccounts_;
    std::unique_ptr<ScriptEngine> scripts_;
    uint32_t nextPlayerId_ = 0x10000000;
    uint32_t nextNpcId_ = 0x40000000;
    uint32_t nextMonsterId_ = 0x60000000;
    std::mt19937 rng_{std::random_device{}()};
    std::unordered_map<std::string, MonsterType> monsterTypes_;  // key: lower-case name
    struct Spawn {
        std::string map;
        Position center;
        int radius = 3;
        std::string monster;
        int count = 1;
        int respawnSec = 30;
        std::vector<uint32_t> alive;
        Clock::time_point nextSpawnAt{};
    };
    std::vector<Spawn> spawns_;
    struct Decay {
        std::string map;
        Position pos;
        uint16_t typeId;
        Clock::time_point at;
    };
    std::vector<Decay> decays_;
    Clock::time_point nextSpawnCheck_{};
    bool running_ = false;
};

}  // namespace g2d
