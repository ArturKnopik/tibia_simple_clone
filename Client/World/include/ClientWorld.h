#pragma once
#include "Assets/Assets.h"
#include "Item/Equipment.h"
#include "Item/Inventory.h"
#include "Item/ItemType.h"
#include "Map/Viewport.h"
#include "Protocol/Protocol.h"

#include <chrono>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

using ClientClock = std::chrono::steady_clock;

struct ClientCreature
{
	CreatureInfo info;
	Position position;
	Position from;
	ClientClock::time_point walkStart{};
	int walkMilliseconds = 0;
	std::string speech;
	ClientClock::time_point speechUntil{};

	// 0..1 progress of the current step, 1 when idle
	float walkProgress(ClientClock::time_point now) const
	{
		if (walkMilliseconds <= 0) {
			return 1.f;
		}
		const float progress =
		    std::chrono::duration<float, std::milli>(now - walkStart).count() / float(walkMilliseconds);
		return progress >= 1.f ? 1.f : (progress < 0.f ? 0.f : progress);
	}
};

// A magic effect playing once on a tile, from its first frame (frames and timing from the "effects" assets).
struct ClientEffect
{
	Position position;
	EffectId id;
	ClientClock::time_point start;
	std::chrono::milliseconds duration; // all frames once
};

// A missile flying from `from` to `to`; the client animates its frames (drawn facing east) and rotates it
// towards the target.
struct ClientMissile
{
	Position from;
	Position to;
	MissileId type;
	ClientClock::time_point start;
	int millisecondsPerTile = 60; // AssetSettings::missileMillisecondsPerTile
	uint8_t animationPhase = 0;   // start frame offset when the missile's animation is not synchronised

	std::chrono::milliseconds flightTime() const; // proportional to the distance, at least one tile
};

struct AnimatedText
{
	Position position;
	TextColor color;
	std::string text;
	ClientClock::time_point start;
};

struct PlayerStats
{
	uint32_t health = 0, maxHealth = 0;
	uint32_t mana = 0, maxMana = 0;
	uint16_t level = 0;
	uint64_t experience = 0;
	uint64_t levelStart = 0;
	uint64_t nextLevel = 0;
	uint16_t attack = 0;
	uint16_t defense = 0;
	uint16_t armor = 0;
	int16_t speed = 0;
};

struct ChatLine
{
	std::string text;
	MessageType type;
	ClientClock::time_point time;
};

// Client-side mirror of the visible part of the world, built only from server messages.
class ClientWorld
{
public:
	ClientWorld(const ItemTypes& types, const Assets& assets) : m_types(types), m_assets(assets) {}

	// Returns false for unknown opcodes. Throws ProtocolError on malformed data.
	bool handle(ServerOp operation, NetworkMessage& incomingMessage);

	uint32_t selfId = 0;
	Position center;            // authoritative player position
	std::string mapId, mapName; // the world map, sent on entering the world
	bool hasMap = false;
	bool walkPending = false;
	ClientClock::time_point walkSentAt{};
	std::deque<ChatLine> chat; // the newest lines; the HUD copies new ones into its chat window
	uint64_t chatSerial = 0;   // number of lines ever added
	std::vector<ClientEffect> effects;
	std::vector<ClientMissile> missiles;
	Inventory inventory;           // mirror of the server inventory
	uint64_t inventoryVersion = 0; // incremented on every inventory / equipment message (the HUD refreshes on change)
	Equipment equipment;           // mirror of what the player wears
	std::vector<AnimatedText> texts;
	PlayerStats stats;
	uint32_t attackTarget = 0; // creature id we are attacking (confirmed or cleared by the server)
	size_t tilesReceived = 0;
	size_t slicesReceived = 0;

	const std::unordered_map<Position, NetTile, PositionHash>& tiles() const { return m_tiles; }
	const NetTile* tile(const Position& position) const
	{
		auto found = m_tiles.find(position);
		return found == m_tiles.end() ? nullptr : &found->second;
	}
	std::unordered_map<uint32_t, ClientCreature>& creatures() { return m_creatures; } // on the map, in view
	// Every creature the server has sent in full and not told us to forget (see MAX_KNOWN_CREATURES).
	const std::unordered_map<uint32_t, CreatureInfo>& knownCreatures() const { return m_known; }
	const ClientCreature* self() const
	{
		auto found = m_creatures.find(selfId);
		return found == m_creatures.end() ? nullptr : &found->second;
	}
	bool isBlocked(const Position& position) const; // client-side hint only (debug overlay)
	int firstVisibleFloor() const;
	void addChat(std::string text, MessageType type);
	void pruneEffects(ClientClock::time_point now); // drops finished effects and missiles

private:
	void setTile(const Position& position, NetTile&& tile);
	void assignAnimationPhases(const Position& position, NetTile& tile) const;
	void placeCreature(const NetCreature& creature, const Position& position);
	// Adds or refreshes the creature in the known list; throws ProtocolError for an id we were never sent.
	const CreatureInfo& learnCreature(const NetCreature& creature);
	void purgeOutOfView();
	void clearWorld(); // drops tiles and all creatures except the player
	void readArea(NetworkMessage& incomingMessage, int originX, int originY, int areaWidth, int areaHeight);

	void onFullMap(NetworkMessage& incomingMessage);
	void onMapSlice(NetworkMessage& incomingMessage);
	void onTileUpdate(NetworkMessage& incomingMessage);
	void onCreatureAdd(NetworkMessage& incomingMessage);
	void onCreatureRemove(NetworkMessage& incomingMessage);
	void onCreatureMove(NetworkMessage& incomingMessage);
	void onCreatureTurn(NetworkMessage& incomingMessage);
	void onCreatureSay(NetworkMessage& incomingMessage);
	void onCancelWalk(NetworkMessage& incomingMessage);
	void onCreatureHealth(NetworkMessage& incomingMessage);
	void onMagicEffect(NetworkMessage& incomingMessage);
	void onTextMessage(NetworkMessage& incomingMessage);
	void onAnimatedText(NetworkMessage& incomingMessage);
	void onPlayerStats(NetworkMessage& incomingMessage);
	void onDistanceEffect(NetworkMessage& incomingMessage);
	void onInventoryContent(NetworkMessage& incomingMessage);
	void onInventorySlot(NetworkMessage& incomingMessage);
	void onEquipmentContent(NetworkMessage& incomingMessage);
	void onEquipmentSlot(NetworkMessage& incomingMessage);
	std::optional<Item> readInventoryItem(NetworkMessage& incomingMessage) const;

	const ItemTypes& m_types;
	const Assets& m_assets;
	std::unordered_map<Position, NetTile, PositionHash> m_tiles;
	std::unordered_map<uint32_t, ClientCreature> m_creatures;
	std::unordered_map<uint32_t, CreatureInfo> m_known;
};

} // namespace g2d
