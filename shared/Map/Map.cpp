#include "Map/Map.h"

#include <algorithm>

namespace g2d {

Tile* Map::getTile(const Position& p) {
    auto it = sectors_.find(sectorKey(p));
    return it == sectors_.end() ? nullptr : it->second->tiles[slot(p)].get();
}

const Tile* Map::getTile(const Position& p) const {
    auto it = sectors_.find(sectorKey(p));
    return it == sectors_.end() ? nullptr : it->second->tiles[slot(p)].get();
}

Tile& Map::getOrCreateTile(const Position& p) {
    auto& sec = sectors_[sectorKey(p)];
    if (!sec) {
        sec = std::make_unique<Sector>();
    }
    auto& t = sec->tiles[slot(p)];
    if (!t) {
        t = std::make_unique<Tile>(p);
        ++tileCount_;
    }
    return *t;
}

bool Map::removeTile(const Position& p) {
    auto it = sectors_.find(sectorKey(p));
    if (it == sectors_.end()) {
        return false;
    }
    auto& t = it->second->tiles[slot(p)];
    if (!t) {
        return false;
    }
    t.reset();
    --tileCount_;
    return true;
}

void Map::clear() {
    sectors_.clear();
    cells_.clear();
    tileCount_ = 0;
}

std::vector<const Tile*> Map::sortedTiles() const {
    std::vector<const Tile*> v;
    v.reserve(tileCount_);
    forEachTile([&](const Tile& t) { v.push_back(&t); });
    std::sort(v.begin(), v.end(), [](const Tile* a, const Tile* b) {
        const auto& pa = a->position();
        const auto& pb = b->position();
        return std::tie(pa.z, pa.y, pa.x) < std::tie(pb.z, pb.y, pb.x);
    });
    return v;
}

void Map::indexCreature(uint32_t cid, const Position& p) {
    cells_[cellKey(p.x >> CELL_BITS, p.y >> CELL_BITS, p.z)].push_back(cid);
}

void Map::unindexCreature(uint32_t cid, const Position& p) {
    auto it = cells_.find(cellKey(p.x >> CELL_BITS, p.y >> CELL_BITS, p.z));
    if (it == cells_.end()) {
        return;
    }
    auto& v = it->second;
    v.erase(std::remove(v.begin(), v.end(), cid), v.end());
    if (v.empty()) {
        cells_.erase(it);
    }
}

}  // namespace g2d
