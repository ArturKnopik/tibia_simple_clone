#pragma once
#include "Core/Position.h"
#include "Item/Equipment.h"
#include "Map/Map.h"
#include "Network/NetworkMessage.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace g2d {

constexpr uint16_t PROTOCOL_VERSION = 6;

enum class ClientOp : uint32_t
{
	LoginRequest = 0x01,
	EnterWorldRequest = 0x02,
	Logout = 0x03,
	Ping = 0x04,
	Walk = 0x10,
	Turn = 0x11,
	Use = 0x12,
	Say = 0x13,
	Attack = 0x14,           // u32 creature id, 0 = stop attacking
	MoveItem = 0x15,         // ItemLocation from, ItemLocation to, u16 count (0 = whole stack)
	UseInventoryItem = 0x16, // ItemLocation (inventory or equipment slot)
};

enum class ServerOp : uint32_t
{
	LoginResponse = 0x81,
	CharacterData = 0x82,
	EnterWorldResponse = 0x83,
	Pong = 0x84,
	Disconnect = 0x85,
	MapDescription = 0x90, // full visible area (login / teleport)
	MapSlice = 0x91,       // new row/column after a step
	TileUpdate = 0x92,     // full content of one tile
	FloorChange = 0x93,    // full visible area after changing floor
	CreatureAdd = 0xA0,    // position, creature (see writeCreature)
	CreatureRemove = 0xA1, // u32 id: the creature left the view (the client still knows it)
	CreatureMove = 0xA2,
	CreatureTurn = 0xA3,
	CreatureSay = 0xA4,
	CancelWalk = 0xA5,
	CreatureHealth = 0xA6, // u32 id, u8 health percent
	AttackTarget = 0xA7,   // u32 id (0 = target lost / cleared by the server)
	MagicEffect = 0xB0,    // position, u8 effect id (Data/assets.json)
	TextMessage = 0xB1,
	AnimatedText = 0xB2, // floating combat text: position, u8 color, string
	// u32 health, u32 maxHealth, u32 mana, u32 maxMana, u16 level, u64 experience, u64 levelStartExp, u64 nextLevelExp,
	// i16 attack, i16 defense, i16 armor, i16 speed (totals of the worn equipment)
	PlayerStats = 0xB3,
	DistanceEffect = 0xB4,   // position from, position to, u8 missile id (Data/assets.json; the client animates it)
	InventoryContent = 0xC0, // u8 slot count, per slot: u16 item id (0 = empty), u16 count
	InventorySlot = 0xC1,    // u8 slot, u16 item id (0 = empty), u16 count
	EquipmentContent = 0xC2, // u8 slot count (EQUIP_SLOT_COUNT), per slot: u16 item id (0 = empty), u16 count
	EquipmentSlot = 0xC3,    // u8 EquipSlot, u16 item id (0 = empty), u16 count
};

// Text message kinds (chat colours). Speech is client-side only (creature say).
enum class MessageType : uint8_t
{
	Status = 0,
	Event = 1,
	Warning = 2,
	Look = 3,
	Speech = 10
};
inline bool isValidServerMessageType(uint8_t type) { return type <= uint8_t(MessageType::Look); }

// Magic effects and missiles are sent as their id in Data/assets.json (see Assets/Assets.h).
using EffectId = uint8_t;
using MissileId = uint8_t;

// Where an item is (source / destination of ClientOp::MoveItem).
enum class ItemLocationType : uint8_t
{
	World = 0,
	Inventory = 1,
	Equipment = 2
};
struct ItemLocation
{
	ItemLocationType type = ItemLocationType::World;
	Position position;   // World: tile
	uint16_t itemId = 0; // World source: the top item the client saw (guards against stale clicks)
	uint8_t slot = 0;    // Inventory: slot index, Equipment: EquipSlot

	static ItemLocation world(const Position& position, uint16_t itemId = 0)
	{
		return {ItemLocationType::World, position, itemId, 0};
	}
	static ItemLocation inventory(uint8_t slot) { return {ItemLocationType::Inventory, {}, 0, slot}; }
	static ItemLocation equipment(EquipSlot slot) { return {ItemLocationType::Equipment, {}, 0, uint8_t(slot)}; }
};
void writeItemLocation(NetworkMessage& message, const ItemLocation& location);
ItemLocation readItemLocation(NetworkMessage& message);

enum class TextColor : uint8_t
{
	Damage = 0,
	Miss = 1,
	Heal = 2,
	Experience = 3,
	PlayerDamage = 4
};

enum class CreatureType : uint8_t
{
	Player = 0,
	Npc = 1,
	Monster = 2
};

// Network representation of a creature (shared by server/client).
struct CreatureInfo
{
	uint32_t id = 0;
	std::string name;
	CreatureType type = CreatureType::Player;
	uint16_t outfit = 0;
	Direction direction = Direction::South;
	uint16_t stepMilliseconds = 300;
	uint8_t health = 100; // percent
};

constexpr uint8_t NET_ITEM_TRANSITION = 0x01; // NetItem::flags: the item has a transition (stairs, teleport)
constexpr uint8_t NET_ITEM_ACTION = 0x02;     // NetItem::flags: the item has a script action

struct NetItem
{
	uint16_t id = 0;
	uint16_t count = 1;
	uint8_t flags = 0; // NET_ITEM_* bits
	// Client only, not sent: start frame offset of a non-synchronised animation (see AnimationTimers).
	uint8_t animationPhase = 0;
};

// Known creatures: the server remembers, per player, which creatures that client has been sent in full (id,
// name, type). Those are sent again as their id plus the state that changes; any other creature is sent in full
// and becomes known. The list is bounded: to add one to a full list the server names a known creature that is
// out of sight, which the client forgets. Leaving the view (CreatureRemove) or dying does not forget a creature.
constexpr size_t MAX_KNOWN_CREATURES = 250;
constexpr uint8_t CREATURE_KNOWN = 0;   // u32 id
constexpr uint8_t CREATURE_UNKNOWN = 1; // u32 id to forget (0 = none), u32 id, string name, u8 type

// A creature as read from the network; for a known one the name and type come from the receiver's list.
struct NetCreature
{
	bool known = false;
	uint32_t forget = 0; // unknown only: known creature the receiver drops to make room
	CreatureInfo info;
};

struct NetTile
{
	std::vector<NetItem> items;
	std::vector<NetCreature> creatures;
	uint8_t tileFlags = 0;
};

// Finds the creatures of a tile (null = left out) and writes each one for the receiver. Without `write` every
// creature is written as unknown.
struct CreatureEncoder
{
	std::function<const CreatureInfo*(uint32_t)> lookup;
	std::function<void(NetworkMessage&, const CreatureInfo&)> write;
};

// u8 CREATURE_KNOWN / CREATURE_UNKNOWN, the ids (and name, type), then u16 outfit, u8 dir, u16 stepMs, u8 health.
void writeCreature(NetworkMessage& message, const CreatureInfo& creature, bool known, uint32_t forget = 0);
NetCreature readCreature(NetworkMessage& message);
void writeTileContent(NetworkMessage& message, const Tile& tile, const CreatureEncoder& creatures);
NetTile readTileContent(NetworkMessage& message);

// Encodes a viewer-relative area (see forEachAreaPosition). Empty runs are compressed.
void encodeArea(NetworkMessage& message, const Map& map, int originX, int originY, int floor, int areaWidth,
                int areaHeight, const CreatureEncoder& creatures);
// Decodes the matching area; calls onTile(position, tile) for every in-range position (empty tiles included).
void decodeArea(NetworkMessage& message, int originX, int originY, int floor, int areaWidth, int areaHeight,
                const std::function<void(const Position&, NetTile&&)>& onTile);

constexpr uint8_t AREA_SKIP = 0xFE;
constexpr size_t MAX_ITEMS_PER_TILE = 64;
constexpr size_t MAX_CREATURES_PER_TILE = 16;

// Message builders: every message body starts with a uint32 opcode (action id).
inline NetworkMessage message(ServerOp operation)
{
	NetworkMessage outgoingMessage;
	outgoingMessage.addOpcode(static_cast<NetworkMessage::Opcode>(operation));
	return outgoingMessage;
}
inline NetworkMessage message(ClientOp operation)
{
	NetworkMessage outgoingMessage;
	outgoingMessage.addOpcode(static_cast<NetworkMessage::Opcode>(operation));
	return outgoingMessage;
}

} // namespace g2d
