#include "EditorDocument.h"

#include <algorithm>

#include "Protocol/Protocol.h"
#include "Serialization/MapIO.h"

namespace g2d {

void EditorDocument::newMap(const std::string& id, const std::string& name, uint16_t w, uint16_t h, uint16_t fillGround, uint8_t z) {
    map.clear();
    map.id = id;
    map.name = name;
    map.width = w;
    map.height = h;
    map.spawn = {uint16_t(w / 2), uint16_t(h / 2), z};
    map.script.clear();
    map.metadata = nlohmann::json::object();
    map.tilesets.clear();
    for (auto& [k, v] : types_.sheets) {
        map.tilesets.push_back(k);
    }
    if (fillGround && types_.get(fillGround)) {
        for (uint16_t x = 0; x < w; ++x) {
            for (uint16_t y = 0; y < h; ++y) {
                map.getOrCreateTile({x, y, z}).addItem(Item(fillGround), types_);
            }
        }
    }
    undo_.clear();
    redo_.clear();
    path.clear();
    dirty = true;
}

bool EditorDocument::load(const std::filesystem::path& file, std::string& error) {
    Map m;
    if (!loadMap(file, m, types_, error)) {
        return false;
    }
    map.clear();
    map.id = m.id;
    map.name = m.name;
    map.width = m.width;
    map.height = m.height;
    map.spawn = m.spawn;
    map.script = m.script;
    map.tilesets = m.tilesets;
    map.metadata = m.metadata;
    m.forEachTile([&](const Tile& t) {
        Tile& nt = map.getOrCreateTile(t.position());
        nt.flags = t.flags;
        nt.itemsMutable() = t.items();
    });
    path = file;
    undo_.clear();
    redo_.clear();
    dirty = false;
    return true;
}

bool EditorDocument::save(const std::filesystem::path& file, std::string& error) {
    if (!saveMap(file, map, error)) {
        return false;
    }
    path = file;
    dirty = false;
    return true;
}

EditorDocument::TileState EditorDocument::capture(const Position& p) const {
    TileState s;
    if (const Tile* t = map.getTile(p)) {
        s.exists = true;
        s.items = t->items();
        s.flags = t->flags;
    }
    return s;
}

void EditorDocument::apply(const Position& p, const TileState& s) {
    if (!s.exists) {
        map.removeTile(p);
        return;
    }
    Tile& t = map.getOrCreateTile(p);
    t.itemsMutable() = s.items;
    t.flags = s.flags;
}

void EditorDocument::begin(const std::string& label) {
    if (depth_++ == 0) {
        current_ = Op{label, {}};
        touched_.clear();
    }
}

void EditorDocument::end() {
    if (depth_ == 0 || --depth_ > 0) {
        return;
    }
    Op op = std::move(*current_);
    current_.reset();
    for (auto& c : op.changes) {
        c.after = capture(c.pos);
    }
    std::erase_if(op.changes, [](const Change& c) { return c.before == c.after; });
    if (op.changes.empty() && op.oldW == op.newW && op.oldH == op.newH) {
        return;
    }
    undo_.push_back(std::move(op));
    if (undo_.size() > MAX_UNDO) {
        undo_.erase(undo_.begin());
    }
    redo_.clear();
    dirty = true;
}

void EditorDocument::autoBegin() {
    autoOp_ = depth_ == 0;
    if (autoOp_) {
        begin("edit");
    }
}
void EditorDocument::autoEnd() {
    if (autoOp_) {
        autoOp_ = false;
        end();
    }
}

Tile* EditorDocument::touch(const Position& p, bool create) {
    if (!map.inBounds(p)) {
        return nullptr;
    }
    if (current_ && !touched_.count(p)) {
        touched_[p] = current_->changes.size();
        current_->changes.push_back({p, capture(p), {}});
    }
    return create ? &map.getOrCreateTile(p) : map.getTile(p);
}

bool EditorDocument::placeItem(const Position& p, const Item& item) {
    const ItemType* type = types_.get(item.typeId);
    if (!type || !map.inBounds(p)) {
        return false;
    }
    if (const Tile* t = map.getTile(p)) {
        if (t->items().size() >= MAX_ITEMS_PER_TILE) {
            return false;
        }
        for (auto& it : t->items()) {  // do not stack the same item twice in one layer while dragging
            const ItemType* ot = types_.get(it.typeId);
            if (it.typeId == item.typeId && ot && ot->kind == type->kind) {
                return false;
            }
        }
    }
    autoBegin();
    touch(p, true)->addItem(item, types_);
    autoEnd();
    return true;
}

bool EditorDocument::removeTopItem(const Position& p) {
    const Tile* t = map.getTile(p);
    if (!t || t->items().empty()) {
        return false;
    }
    return removeItemAt(p, t->items().size() - 1);
}

bool EditorDocument::removeItemAt(const Position& p, size_t index) {
    const Tile* t = map.getTile(p);
    if (!t || index >= t->items().size()) {
        return false;
    }
    autoBegin();
    Tile* tt = touch(p, false);
    tt->removeItem(index);
    if (tt->items().empty() && tt->flags == 0) {
        map.removeTile(p);
    }
    autoEnd();
    return true;
}

bool EditorDocument::shiftItem(const Position& p, size_t index, int delta) {
    Tile* t = map.getTile(p);
    if (!t) {
        return false;
    }
    Tile copy = *t;
    if (!copy.shiftItem(index, delta, types_)) {
        return false;
    }
    autoBegin();
    touch(p, false)->shiftItem(index, delta, types_);
    autoEnd();
    return true;
}

bool EditorDocument::replaceItem(const Position& p, size_t index, const Item& item) {
    const Tile* t = map.getTile(p);
    if (!t || index >= t->items().size() || t->items()[index].typeId != item.typeId) {
        return false;
    }
    if (t->items()[index] == item) {
        return false;
    }
    autoBegin();
    touch(p, false)->itemsMutable()[index] = item;
    autoEnd();
    return true;
}

bool EditorDocument::setFlags(const Position& p, uint8_t flags) {
    if (!map.inBounds(p)) {
        return false;
    }
    const Tile* t = map.getTile(p);
    if ((t ? t->flags : 0) == flags) {
        return false;
    }
    autoBegin();
    touch(p, true)->flags = flags;
    autoEnd();
    return true;
}

bool EditorDocument::clearTile(const Position& p) {
    if (!map.getTile(p)) {
        return false;
    }
    autoBegin();
    touch(p, false);
    map.removeTile(p);
    autoEnd();
    return true;
}

void EditorDocument::resize(uint16_t w, uint16_t h) {
    if (w == 0 || h == 0) {
        return;
    }
    begin("resize");
    current_->oldW = map.width;
    current_->oldH = map.height;
    current_->newW = w;
    current_->newH = h;
    std::vector<Position> outside;
    map.forEachTile([&](const Tile& t) {
        if (t.position().x >= w || t.position().y >= h) {
            outside.push_back(t.position());
        }
    });
    for (auto& p : outside) {
        touch(p, false);
        map.removeTile(p);
    }
    map.width = w;
    map.height = h;
    if (!map.inBounds(map.spawn)) {
        map.spawn = {uint16_t(w / 2), uint16_t(h / 2), map.spawn.z};
    }
    end();
}

bool EditorDocument::undo() {
    if (undo_.empty() || depth_) {
        return false;
    }
    Op op = std::move(undo_.back());
    undo_.pop_back();
    if (op.oldW) {
        map.width = op.oldW;
        map.height = op.oldH;
    }
    for (auto it = op.changes.rbegin(); it != op.changes.rend(); ++it) {
        apply(it->pos, it->before);
    }
    redo_.push_back(std::move(op));
    dirty = true;
    return true;
}

bool EditorDocument::redo() {
    if (redo_.empty() || depth_) {
        return false;
    }
    Op op = std::move(redo_.back());
    redo_.pop_back();
    if (op.newW) {
        map.width = op.newW;
        map.height = op.newH;
    }
    for (auto& c : op.changes) {
        apply(c.pos, c.after);
    }
    undo_.push_back(std::move(op));
    dirty = true;
    return true;
}

void EditorDocument::copy(int x0, int y0, int x1, int y1, int z) {
    clipboard_.clear();
    if (x0 > x1) {
        std::swap(x0, x1);
    }
    if (y0 > y1) {
        std::swap(y0, y1);
    }
    for (int x = std::max(0, x0); x <= x1; ++x) {
        for (int y = std::max(0, y0); y <= y1; ++y) {
            if (const Tile* t = map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)})) {
                clipboard_.push_back({x - x0, y - y0, t->items(), t->flags});
            }
        }
    }
}

void EditorDocument::erase(int x0, int y0, int x1, int y1, int z) {
    if (x0 > x1) {
        std::swap(x0, x1);
    }
    if (y0 > y1) {
        std::swap(y0, y1);
    }
    begin("delete");
    for (int x = std::max(0, x0); x <= x1; ++x) {
        for (int y = std::max(0, y0); y <= y1; ++y) {
            clearTile({uint16_t(x), uint16_t(y), uint8_t(z)});
        }
    }
    end();
}

void EditorDocument::cut(int x0, int y0, int x1, int y1, int z) {
    copy(x0, y0, x1, y1, z);
    erase(x0, y0, x1, y1, z);
}

void EditorDocument::paste(const Position& at) {
    if (clipboard_.empty()) {
        return;
    }
    begin("paste");
    for (auto& c : clipboard_) {
        const int x = at.x + c.dx, y = at.y + c.dy;
        if (x > 0xFFFF || y > 0xFFFF) {
            continue;
        }
        const Position p{uint16_t(x), uint16_t(y), at.z};
        if (!map.inBounds(p)) {
            continue;
        }
        Tile* t = touch(p, true);
        t->itemsMutable() = c.items;
        t->flags = c.flags;
    }
    end();
}

std::vector<std::string> EditorDocument::validate() const {
    std::vector<std::string> out;
    bool spawnOk = false;
    if (const Tile* s = map.getTile(map.spawn)) {
        spawnOk = s->isWalkable(types_);
    }
    if (!spawnOk) {
        out.push_back("Spawn " + map.spawn.str() + " is not walkable");
    }
    map.forEachTile([&](const Tile& t) {
        // tiles without ground (floating decorations) are allowed
        for (auto& it : t.items()) {
            if (!types_.get(it.typeId)) {
                out.push_back(t.position().str() + ": unknown item " + std::to_string(it.typeId));
            }
            if (!it.transition) {
                continue;
            }
            if (!it.transition->destMap.empty() && it.transition->destMap != map.id) {
                continue;  // checked by server at load
            }
            const Tile* d = map.getTile(it.transition->dest);
            if (!d || !d->isWalkable(types_)) {
                out.push_back(t.position().str() + ": transition target " + it.transition->dest.str() + " is not walkable");
            } else if (d->transitionItem() && transitionTriggersOnStep(d->transitionItem()->transition->type)) {
                out.push_back(t.position().str() + ": transition target " + it.transition->dest.str() + " is itself a transition (loop)");
            }
        }
    });
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace g2d
