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
	Position pos;
	Position from;
	ClientClock::time_point walkStart{};
	int walkMs = 0;
	std::string speech;
	ClientClock::time_point speechUntil{};

	// 0..1 progress of the current step, 1 when idle
	float walkProgress(ClientClock::time_point now) const
	{
		if (walkMs <= 0) {
			return 1.f;
		}
		const float t = std::chrono::duration<float, std::milli>(now - walkStart).count() / float(walkMs);
		return t >= 1.f ? 1.f : (t < 0.f ? 0.f : t);
	}
};

// A magic effect playing on a tile (frames and timing from Data/assets.json).
struct ClientEffect
{
	Position pos;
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
	int msPerTile = 60; // Assets::missileMsPerTile

	std::chrono::milliseconds flightTime() const; // proportional to the distance, at least one tile
};

struct AnimatedText
{
	Position pos;
	TextColor color;
	std::string text;
	ClientClock::time_point start;
};

struct PlayerStats
{
	uint32_t health = 0, maxHealth = 0;
	uint16_t level = 0;
	uint64_t experience = 0, levelStart = 0, nextLevel = 0;
	int attack = 0, defense = 0, armor = 0, speed = 0; // equipment totals (armor includes the level part)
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
	bool handle(ServerOp op, NetworkMessage& r);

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
	const NetTile* tile(const Position& p) const
	{
		auto it = m_tiles.find(p);
		return it == m_tiles.end() ? nullptr : &it->second;
	}
	std::unordered_map<uint32_t, ClientCreature>& creatures() { return m_creatures; }
	const ClientCreature* self() const
	{
		auto it = m_creatures.find(selfId);
		return it == m_creatures.end() ? nullptr : &it->second;
	}
	bool isBlocked(const Position& p) const; // client-side hint only (debug overlay)
	int firstVisibleFloor() const;
	void addChat(std::string text, MessageType type);
	void pruneEffects(ClientClock::time_point now); // drops finished effects and missiles

private:
	void setTile(const Position& p, NetTile&& t);
	void placeCreature(const CreatureInfo& info, const Position& p);
	void purgeOutOfView();
	void clearWorld(); // drops tiles and all creatures except the player
	void readArea(NetworkMessage& r, int x0, int y0, int w, int h);

	void onFullMap(NetworkMessage& r);
	void onMapSlice(NetworkMessage& r);
	void onTileUpdate(NetworkMessage& r);
	void onCreatureAdd(NetworkMessage& r);
	void onCreatureRemove(NetworkMessage& r);
	void onCreatureMove(NetworkMessage& r);
	void onCreatureTurn(NetworkMessage& r);
	void onCreatureSay(NetworkMessage& r);
	void onCancelWalk(NetworkMessage& r);
	void onCreatureHealth(NetworkMessage& r);
	void onMagicEffect(NetworkMessage& r);
	void onTextMessage(NetworkMessage& r);
	void onAnimatedText(NetworkMessage& r);
	void onPlayerStats(NetworkMessage& r);
	void onDistanceEffect(NetworkMessage& r);
	void onInventoryContent(NetworkMessage& r);
	void onInventorySlot(NetworkMessage& r);
	void onEquipmentContent(NetworkMessage& r);
	void onEquipmentSlot(NetworkMessage& r);
	std::optional<Item> readInventoryItem(NetworkMessage& r) const;

	const ItemTypes& m_types;
	const Assets& m_assets;
	std::unordered_map<Position, NetTile, PositionHash> m_tiles;
	std::unordered_map<uint32_t, ClientCreature> m_creatures;
};

} // namespace g2d
