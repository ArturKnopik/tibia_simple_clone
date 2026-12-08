#pragma once
#include <chrono>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "Item/ItemType.h"
#include "Map/Viewport.h"
#include "Protocol/Protocol.h"

namespace g2d {

using ClientClock = std::chrono::steady_clock;

struct ClientCreature {
    CreatureInfo info;
    Position pos;
    Position from;
    ClientClock::time_point walkStart{};
    int walkMs = 0;
    std::string speech;
    ClientClock::time_point speechUntil{};

    // 0..1 progress of the current step, 1 when idle
    float walkProgress(ClientClock::time_point now) const {
        if (walkMs <= 0) {
            return 1.f;
        }
        const float t = std::chrono::duration<float, std::milli>(now - walkStart).count() / float(walkMs);
        return t >= 1.f ? 1.f : (t < 0.f ? 0.f : t);
    }
};

struct ClientEffect {
    Position pos;
    uint8_t id;
    ClientClock::time_point start;
};

struct AnimatedText {
    Position pos;
    TextColor color;
    std::string text;
    ClientClock::time_point start;
};

struct PlayerStats {
    uint32_t health = 0, maxHealth = 0;
    uint16_t level = 0;
    uint64_t experience = 0, levelStart = 0, nextLevel = 0;
};

struct ChatLine {
    std::string text;
    uint8_t type;  // 0 status, 1 event, 2 warning, 3 look, 10 speech
    ClientClock::time_point time;
};

// Client-side mirror of the visible part of the world, built only from server messages.
class ClientWorld {
public:
    explicit ClientWorld(const ItemTypes& types) : types_(types) {}

    // Returns false for unknown opcodes. Throws ProtocolError on malformed data.
    bool handle(ServerOp op, NetworkMessage& r);

    uint32_t selfId = 0;
    Position center;  // authoritative player position
    std::string mapId, mapName;
    bool hasMap = false;
    bool walkPending = false;
    ClientClock::time_point walkSentAt{};
    std::deque<ChatLine> chat;  // the newest lines; the HUD copies new ones into its chat window
    uint64_t chatSerial = 0;    // number of lines ever added
    std::vector<ClientEffect> effects;
    std::vector<AnimatedText> texts;
    PlayerStats stats;
    uint32_t attackTarget = 0;  // creature id we are attacking (confirmed or cleared by the server)
    size_t tilesReceived = 0;
    size_t slicesReceived = 0;

    const std::unordered_map<Position, NetTile, PositionHash>& tiles() const { return tiles_; }
    const NetTile* tile(const Position& p) const {
        auto it = tiles_.find(p);
        return it == tiles_.end() ? nullptr : &it->second;
    }
    std::unordered_map<uint32_t, ClientCreature>& creatures() { return creatures_; }
    const ClientCreature* self() const {
        auto it = creatures_.find(selfId);
        return it == creatures_.end() ? nullptr : &it->second;
    }
    bool isBlocked(const Position& p) const;  // client-side hint only (debug overlay)
    int firstVisibleFloor() const;
    void addChat(std::string text, uint8_t type);

private:
    void setTile(const Position& p, NetTile&& t);
    void placeCreature(const CreatureInfo& info, const Position& p);
    void purgeOutOfView();
    void clearWorld();  // drops tiles and all creatures except the player
    void readArea(NetworkMessage& r, int x0, int y0, int w, int h);

    void onFullMap(NetworkMessage& r);
    void onMapSlice(NetworkMessage& r);
    void onMapChange(NetworkMessage& r);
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

    const ItemTypes& types_;
    std::unordered_map<Position, NetTile, PositionHash> tiles_;
    std::unordered_map<uint32_t, ClientCreature> creatures_;
};

}  // namespace g2d
