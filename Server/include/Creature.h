#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Core/Thing.h"
#include "Map/Map.h"
#include "Protocol/Protocol.h"

namespace g2d {

// Receives outgoing messages for a player (implemented by the network Session; mocked in tests).
class ClientSink {
public:
    virtual ~ClientSink() = default;
    virtual void sendRaw(std::vector<uint8_t> message) = 0;
    virtual void kick(const std::string& reason) = 0;
};

class Creature : public Thing {
public:
    using Clock = std::chrono::steady_clock;

    bool isCreature() const override { return true; }
    virtual bool isPlayer() const { return false; }
    virtual bool isNpc() const { return false; }
    virtual bool isMonster() const { return false; }
    bool isDead() const { return health <= 0; }
    uint8_t healthPercent() const {
        return maxHealth <= 0 ? 0 : uint8_t(std::clamp(int((int64_t(health) * 100 + maxHealth - 1) / maxHealth), 0, 100));
    }

    uint32_t id() const { return info.id; }
    const std::string& name() const { return info.name; }

    CreatureInfo info;
    Position pos;
    Map* map = nullptr;
    Clock::time_point nextStepAt{};
    int health = 100;
    int maxHealth = 100;
    uint32_t attackTarget = 0;  // creature id being attacked
    Clock::time_point nextAttackAt{};
    // Floor step (stairs/holes/ladders) performed when the current walk animation ends.
    std::optional<std::pair<Position, Position>> pendingFloorStep;  // (expected current position, destination)
};

class Player final : public Creature {
public:
    bool isPlayer() const override { return true; }

    void send(NetworkMessage&& w) {
        if (sink) {
            sink->sendRaw(std::move(w.data()));
        }
    }

    std::shared_ptr<ClientSink> sink;
    std::string accountLogin;
    std::optional<Direction> pendingWalk;
    std::map<std::string, int64_t> storage;  // quest/progress values (Lua)
    int level = 1;
    uint64_t experience = 0;
    Clock::time_point lastCombatAt{};
    Clock::time_point nextRegenAt{};
};

// Static monster definition loaded from the files listed in Data/monsters.json.
struct MonsterType {
    std::string name;
    uint16_t outfit = 4;
    int health = 20;
    int stepMs = 600;
    int minDamage = 1, maxDamage = 5;
    int attackMs = 2000;
    int range = 1;  // 1 = melee, >1 = distance attack (needs line of sight)
    int armor = 0;  // flat damage reduction
    int experience = 10;
    int viewRange = 6;
    uint16_t corpse = 0;   // item placed on death (0 = none)
    bool passive = false;  // attacks only when attacked first
};

class Monster final : public Creature {
public:
    bool isMonster() const override { return true; }
    const MonsterType* type = nullptr;
    Position home;
    int spawnIndex = -1;
    int wanderRadius = 4;
    Clock::time_point nextThinkAt{};
    Clock::time_point nextWanderAt{};
    bool provoked = false;  // passive monsters fight back once attacked
};

class Npc final : public Creature {
public:
    bool isNpc() const override { return true; }
    Clock::time_point nextThinkAt{};
    Position home;
    int wanderRadius = 3;
};

}  // namespace g2d
