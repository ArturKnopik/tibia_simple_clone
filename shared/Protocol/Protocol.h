#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Core/Position.h"
#include "Map/Map.h"
#include "Network/NetworkMessage.h"

namespace g2d {

constexpr uint16_t PROTOCOL_VERSION = 2;

enum class ClientOp : uint32_t {
    LoginRequest = 0x01,
    EnterWorldRequest = 0x02,
    Logout = 0x03,
    Ping = 0x04,
    Walk = 0x10,
    Turn = 0x11,
    Use = 0x12,
    Say = 0x13,
    Attack = 0x14,  // u32 creature id, 0 = stop attacking
};

enum class ServerOp : uint32_t {
    LoginResponse = 0x81,
    CharacterData = 0x82,
    EnterWorldResponse = 0x83,
    Pong = 0x84,
    Disconnect = 0x85,
    MapDescription = 0x90,  // full visible area (login / teleport)
    MapSlice = 0x91,        // new row/column after a step
    TileUpdate = 0x92,      // full content of one tile
    FloorChange = 0x93,     // full visible area after changing floor
    MapChange = 0x94,       // switching to another map, followed by MapDescription
    CreatureAdd = 0xA0,
    CreatureRemove = 0xA1,
    CreatureMove = 0xA2,
    CreatureTurn = 0xA3,
    CreatureSay = 0xA4,
    CancelWalk = 0xA5,
    CreatureHealth = 0xA6,  // u32 id, u8 health percent
    AttackTarget = 0xA7,    // u32 id (0 = target lost / cleared by the server)
    MagicEffect = 0xB0,
    TextMessage = 0xB1,
    AnimatedText = 0xB2,  // floating combat text: position, u8 color, string
    PlayerStats = 0xB3,   // u32 health, u32 maxHealth, u16 level, u64 experience, u64 levelStartExp, u64 nextLevelExp
};

enum class TextColor : uint8_t { Damage = 0, Miss = 1, Heal = 2, Experience = 3, PlayerDamage = 4 };

enum class CreatureType : uint8_t { Player = 0, Npc = 1, Monster = 2 };

// Network representation of a creature (shared by server/client).
struct CreatureInfo {
    uint32_t id = 0;
    std::string name;
    CreatureType type = CreatureType::Player;
    uint16_t outfit = 0;
    Direction dir = Direction::South;
    uint16_t stepMs = 300;
    uint8_t health = 100;  // percent
};

struct NetItem {
    uint16_t id = 0;
    uint8_t count = 1;
    uint8_t flags = 0;  // bit0: has transition, bit1: has action
};

struct NetTile {
    std::vector<NetItem> items;
    std::vector<CreatureInfo> creatures;
    uint8_t tileFlags = 0;
};

void writeCreature(NetworkMessage& w, const CreatureInfo& c);
CreatureInfo readCreature(NetworkMessage& r);
void writeTileContent(NetworkMessage& w, const Tile& tile, const std::function<const CreatureInfo*(uint32_t)>& creatureLookup);
NetTile readTileContent(NetworkMessage& r);

// Encodes a viewer-relative area (see forEachAreaPosition). Empty runs are compressed.
void encodeArea(NetworkMessage& w, const Map& map, int x0, int y0, int z, int w_, int h,
                const std::function<const CreatureInfo*(uint32_t)>& creatureLookup);
// Decodes the matching area; calls onTile(pos, tile) for every in-range position (empty tiles included).
void decodeArea(NetworkMessage& r, int x0, int y0, int z, int w_, int h, const std::function<void(const Position&, NetTile&&)>& onTile);

constexpr uint8_t AREA_SKIP = 0xFE;
constexpr size_t MAX_ITEMS_PER_TILE = 64;
constexpr size_t MAX_CREATURES_PER_TILE = 16;

// Message builders: every message body starts with a uint32 opcode (action id).
inline NetworkMessage message(ServerOp op) {
    NetworkMessage w;
    w.addOpcode(static_cast<NetworkMessage::Opcode>(op));
    return w;
}
inline NetworkMessage message(ClientOp op) {
    NetworkMessage w;
    w.addOpcode(static_cast<NetworkMessage::Opcode>(op));
    return w;
}

}  // namespace g2d
