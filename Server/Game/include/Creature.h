#pragma once
#include "Core/Thing.h"
#include "Item/Equipment.h"
#include "Item/Inventory.h"
#include "Protocol/Protocol.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

// Receives outgoing messages for a player (implemented by the network Session; mocked in tests).
class ClientSink
{
public:
	virtual ~ClientSink() = default;
	virtual void sendRaw(std::vector<uint8_t> message) = 0;
	virtual void kick(const std::string& reason) = 0;
};

// Every creature lives on the one world map (g_map); only its position is stored here.
class Creature : public Thing
{
public:
	using Clock = std::chrono::steady_clock;

	bool isCreature() const override { return true; }
	virtual bool isPlayer() const { return false; }
	virtual bool isNpc() const { return false; }
	virtual bool isMonster() const { return false; }
	bool isDead() const { return health <= 0; }
	uint8_t healthPercent() const
	{
		return maxHealth <= 0 ? 0
		                      : uint8_t(std::clamp(int((int64_t(health) * 100 + maxHealth - 1) / maxHealth), 0, 100));
	}

	uint32_t id() const { return info.id; }
	const std::string& name() const { return info.name; }

	// Creature events (Lua CreatureEvent names) that fire for this creature; see ScriptEngine.
	bool hasEvent(const std::string& name) const
	{
		return std::find(events.begin(), events.end(), name) != events.end();
	}
	bool registerEvent(const std::string& name)
	{
		if (hasEvent(name)) {
			return false;
		}
		events.push_back(name);
		return true;
	}
	bool unregisterEvent(const std::string& name) { return std::erase(events, name) > 0; }

	CreatureInfo info;
	Position position;
	bool placed = false; // on the map (false while being created / after removal)
	Clock::time_point nextStepAt{};
	int health = 100;
	int maxHealth = 100;
	uint32_t attackTarget = 0; // creature id being attacked
	Clock::time_point nextAttackAt{};
	Clock::time_point nextEventThinkAt{}; // "think" creature events run once per second
	std::vector<std::string> events;
	// Floor step (stairs/holes/ladders) performed when the current walk animation ends.
	std::optional<std::pair<Position, Position>> pendingFloorStep; // (expected current position, destination)
};

// Sum of the attributes of everything a player wears.
struct EquipmentBonus
{
	uint16_t attack = 0;
	uint16_t defense = 0;
	uint16_t armor = 0;
	uint16_t maxHealth = 0;
	int16_t speed = 0;
};

// The creatures a player's client has been sent in full (see MAX_KNOWN_CREATURES in Protocol.h), oldest first.
class KnownCreatures
{
public:
	bool contains(uint32_t id) const { return std::find(m_ids.begin(), m_ids.end(), id) != m_ids.end(); }
	size_t size() const { return m_ids.size(); }
	// Adds `id` (not yet known). Returns the id the client has to forget to make room, 0 when there was room:
	// the oldest one `canForget` allows, else the oldest one that is not `keep`.
	uint32_t add(uint32_t id, const std::function<bool(uint32_t)>& canForget, uint32_t keep)
	{
		uint32_t forgotten = 0;
		if (m_ids.size() >= MAX_KNOWN_CREATURES) {
			auto forgottenEntry = std::find_if(m_ids.begin(), m_ids.end(),
			                                   [&](uint32_t known) { return known != keep && canForget(known); });
			if (forgottenEntry == m_ids.end()) {
				forgottenEntry =
				    std::find_if(m_ids.begin(), m_ids.end(), [&](uint32_t known) { return known != keep; });
			}
			forgotten = *forgottenEntry;
			m_ids.erase(forgottenEntry);
		}
		m_ids.push_back(id);
		return forgotten;
	}

private:
	std::deque<uint32_t> m_ids;
};

class Player final : public Creature
{
public:
	bool isPlayer() const override { return true; }

	void send(NetworkMessage&& outgoingMessage)
	{
		if (sink) {
			sink->sendRaw(std::move(outgoingMessage.data()));
		}
	}

	std::shared_ptr<ClientSink> sink;
	std::string accountLogin;
	std::optional<Direction> pendingWalk;
	KnownCreatures knownCreatures;
	std::map<uint64_t, int64_t> storage; // quest/progress values (Lua)
	Inventory inventory;
	Equipment equipment;
	EquipmentBonus bonus; // recalculated whenever the equipment changes
	int level = 1;
	uint64_t experience = 0;
	int mana = 0, maxMana = 0;
	std::unordered_map<std::string, Clock::time_point> spellCooldowns; // spell words -> ready again at
	Clock::time_point lastCombatAt{};
	Clock::time_point nextRegenAt{};
	uint32_t regenTask = 0;  // pending TaskDispatcher regeneration timer (0 = none)
	uint32_t attackTask = 0; // pending TaskDispatcher auto-attack timer (0 = none)
};

// Monster definition registered by a Lua script (Lua/monsters/*.lua) at startup.
struct MonsterType
{
	std::string name;
	uint16_t outfit = 0; // asset outfit id
	int health = 20;
	int stepMilliseconds = 600;
	int minDamage = 1, maxDamage = 5;
	int attackMilliseconds = 2000;
	int range = 1;                    // 1 = melee, >1 = distance attack (needs line of sight)
	std::optional<MissileId> missile; // shown for distance attacks
	int armor = 0;                    // flat damage reduction
	int defense = 0;                  // chance to block a hit, in percent
	int experience = 10;
	int viewRange = 6;
	uint16_t corpse = 0;             // item placed on death (0 = none)
	bool passive = false;            // attacks only when attacked first
	std::vector<std::string> events; // creature events registered on every monster of this type
};

class Monster final : public Creature
{
public:
	bool isMonster() const override { return true; }
	std::shared_ptr<const MonsterType> type; // shared: a script reload replaces the types, live monsters keep theirs
	Position home;                           // spawn centre (or the creation position)
	int spawnIndex = -1;
	int wanderRadius = 4;
	Clock::time_point nextThinkAt{};
	Clock::time_point nextWanderAt{};
	bool provoked = false; // passive monsters fight back once attacked
};

class Npc final : public Creature
{
public:
	bool isNpc() const override { return true; }
	Clock::time_point nextThinkAt{};
	Position home;
	int wanderRadius = 3;
};

} // namespace g2d
