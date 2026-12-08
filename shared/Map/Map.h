#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

#include "Core/Position.h"
#include "Tile/Tile.h"

namespace g2d {

// World map of one area (e.g. "town"). Tiles are stored sparsely in 32x32 sectors per floor
// for O(1) lookup by X/Y/Z. Creature positions are additionally indexed in 16x16 cells
// for fast spectator queries.
class Map {
public:
    static constexpr int SECTOR_BITS = 5;
    static constexpr int SECTOR_SIZE = 1 << SECTOR_BITS;
    static constexpr int CELL_BITS = 4;

    std::string id;
    std::string name;
    uint16_t width = 64;
    uint16_t height = 64;
    Position spawn{10, 10, SURFACE_Z};
    std::string script;                 // Lua script bound to this map (relative to Lua/)
    std::vector<std::string> tilesets;  // sheet names used (informational, editor)
    nlohmann::json metadata = nlohmann::json::object();

    bool inBounds(const Position& p) const { return p.x < width && p.y < height && p.z <= MAX_Z; }

    Tile* getTile(const Position& p);
    const Tile* getTile(const Position& p) const;
    Tile& getOrCreateTile(const Position& p);
    bool removeTile(const Position& p);
    void clear();
    size_t tileCount() const { return tileCount_; }

    template <class F>
    void forEachTile(F&& f) const {
        for (auto& [k, s] : sectors_) {
            for (auto& t : s->tiles) {
                if (t) {
                    f(*t);
                }
            }
        }
    }
    template <class F>
    void forEachTileMutable(F&& f) {
        for (auto& [k, s] : sectors_) {
            for (auto& t : s->tiles) {
                if (t) {
                    f(*t);
                }
            }
        }
    }
    // Tiles sorted by z, y, x (deterministic order for saving).
    std::vector<const Tile*> sortedTiles() const;

    // Creature spatial index (ids only; owner keeps the objects).
    void indexCreature(uint32_t cid, const Position& p);
    void unindexCreature(uint32_t cid, const Position& p);
    // Calls f(id) for creatures indexed within the inclusive rect on floors [minZ, maxZ].
    template <class F>
    void forEachCreatureIn(int x0, int y0, int x1, int y1, int minZ, int maxZ, F&& f) const {
        x0 = std::max(0, x0);
        y0 = std::max(0, y0);
        for (int z = std::max(0, minZ); z <= std::min(MAX_Z, maxZ); ++z) {
            for (int cx = x0 >> CELL_BITS; cx <= (x1 >> CELL_BITS); ++cx) {
                for (int cy = y0 >> CELL_BITS; cy <= (y1 >> CELL_BITS); ++cy) {
                    auto it = cells_.find(cellKey(cx, cy, z));
                    if (it != cells_.end()) {
                        for (uint32_t cid : it->second) {
                            f(cid);
                        }
                    }
                }
            }
        }
    }

private:
    struct Sector {
        std::array<std::unique_ptr<Tile>, SECTOR_SIZE * SECTOR_SIZE> tiles;
    };
    static uint64_t sectorKey(const Position& p) {
        return (uint64_t(p.z) << 32) | (uint64_t(p.x >> SECTOR_BITS) << 16) | uint64_t(p.y >> SECTOR_BITS);
    }
    static uint64_t cellKey(int cx, int cy, int z) { return (uint64_t(z) << 32) | (uint64_t(cx) << 16) | uint64_t(cy); }
    static size_t slot(const Position& p) { return (p.x & (SECTOR_SIZE - 1)) * SECTOR_SIZE + (p.y & (SECTOR_SIZE - 1)); }

    std::unordered_map<uint64_t, std::unique_ptr<Sector>> sectors_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells_;
    size_t tileCount_ = 0;
};

}  // namespace g2d
