#include "Protocol/Protocol.h"

#include "Map/Viewport.h"

namespace g2d {

void writeCreature(NetworkMessage& w, const CreatureInfo& c) {
    w.add<uint32_t>(c.id);
    w.addString(c.name);
    w.addByte(static_cast<uint8_t>(c.type));
    w.add<uint16_t>(c.outfit);
    w.addByte(static_cast<uint8_t>(c.dir));
    w.add<uint16_t>(c.stepMs);
    w.addByte(c.health);
}

CreatureInfo readCreature(NetworkMessage& r) {
    CreatureInfo c;
    c.id = r.get<uint32_t>();
    c.name = r.getString(64);
    uint8_t t = r.getByte();
    if (t > 2) {
        throw ProtocolError("bad creature type");
    }
    c.type = static_cast<CreatureType>(t);
    c.outfit = r.get<uint16_t>();
    uint8_t d = r.getByte();
    if (!isValidDirection(d)) {
        throw ProtocolError("bad direction");
    }
    c.dir = static_cast<Direction>(d);
    c.stepMs = r.get<uint16_t>();
    c.health = r.getByte();
    if (c.health > 100) {
        throw ProtocolError("bad health");
    }
    return c;
}

void writeTileContent(NetworkMessage& w, const Tile& tile, const std::function<const CreatureInfo*(uint32_t)>& lookup) {
    const auto& items = tile.items();
    const size_t n = std::min(items.size(), MAX_ITEMS_PER_TILE);
    w.addByte(static_cast<uint8_t>(n));
    w.addByte(tile.flags);
    for (size_t i = 0; i < n; ++i) {
        w.add<uint16_t>(items[i].typeId);
        w.addByte(items[i].count);
        w.addByte(uint8_t((items[i].transition ? 1 : 0) | (items[i].actionId ? 2 : 0)));
    }
    std::vector<const CreatureInfo*> cs;
    for (uint32_t id : tile.creatures()) {
        if (auto* c = lookup ? lookup(id) : nullptr; c && cs.size() < MAX_CREATURES_PER_TILE) {
            cs.push_back(c);
        }
    }
    w.addByte(static_cast<uint8_t>(cs.size()));
    for (auto* c : cs) {
        writeCreature(w, *c);
    }
}

NetTile readTileContent(NetworkMessage& r) {
    NetTile t;
    const uint8_t n = r.getByte();
    if (n > MAX_ITEMS_PER_TILE) {
        throw ProtocolError("too many items on tile");
    }
    t.tileFlags = r.getByte();
    t.items.resize(n);
    for (auto& it : t.items) {
        it.id = r.get<uint16_t>();
        it.count = r.getByte();
        it.flags = r.getByte();
    }
    const uint8_t c = r.getByte();
    if (c > MAX_CREATURES_PER_TILE) {
        throw ProtocolError("too many creatures on tile");
    }
    for (uint8_t i = 0; i < c; ++i) {
        t.creatures.push_back(readCreature(r));
    }
    return t;
}

static bool tileHasContent(const Tile* t) {
    return t && (!t->items().empty() || t->hasCreatures() || t->flags);
}

void encodeArea(NetworkMessage& w, const Map& map, int x0, int y0, int z, int w_, int h,
                const std::function<const CreatureInfo*(uint32_t)>& lookup) {
    uint32_t skip = 0;
    auto flush = [&] {
        while (skip > 0) {
            const uint16_t n = static_cast<uint16_t>(std::min<uint32_t>(skip, 0xFFFF));
            w.addByte(AREA_SKIP);
            w.add<uint16_t>(n);
            skip -= n;
        }
    };
    forEachAreaPosition(x0, y0, z, w_, h, [&](int x, int y, int nz) {
        const Tile* t = nullptr;
        if (x >= 0 && y >= 0 && x <= 0xFFFF && y <= 0xFFFF) {
            t = map.getTile(Position{uint16_t(x), uint16_t(y), uint8_t(nz)});
        }
        if (!tileHasContent(t)) {
            ++skip;
            return;
        }
        flush();
        writeTileContent(w, *t, lookup);
    });
    flush();
}

void decodeArea(NetworkMessage& r, int x0, int y0, int z, int w_, int h, const std::function<void(const Position&, NetTile&&)>& onTile) {
    uint32_t skip = 0;
    forEachAreaPosition(x0, y0, z, w_, h, [&](int x, int y, int nz) {
        const bool valid = x >= 0 && y >= 0 && x <= 0xFFFF && y <= 0xFFFF;
        const Position p{uint16_t(valid ? x : 0), uint16_t(valid ? y : 0), uint8_t(nz)};
        if (skip == 0) {
            // peek marker
            uint8_t marker = r.getByte();
            if (marker == AREA_SKIP) {
                skip = r.get<uint16_t>();
                if (skip == 0) {
                    throw ProtocolError("zero skip");
                }
            } else {
                // marker was the item count: re-read tile with this count
                NetTile t;
                if (marker > MAX_ITEMS_PER_TILE) {
                    throw ProtocolError("too many items on tile");
                }
                t.tileFlags = r.getByte();
                t.items.resize(marker);
                for (auto& it : t.items) {
                    it.id = r.get<uint16_t>();
                    it.count = r.getByte();
                    it.flags = r.getByte();
                }
                const uint8_t c = r.getByte();
                if (c > MAX_CREATURES_PER_TILE) {
                    throw ProtocolError("too many creatures on tile");
                }
                for (uint8_t i = 0; i < c; ++i) {
                    t.creatures.push_back(readCreature(r));
                }
                if (valid) {
                    onTile(p, std::move(t));
                }
                return;
            }
        }
        --skip;
        if (valid) {
            onTile(p, NetTile{});
        }
    });
    if (skip != 0) {
        throw ProtocolError("area skip overflow");
    }
}

}  // namespace g2d
