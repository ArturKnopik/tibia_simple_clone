#include "Tile/Tile.h"

#include <algorithm>

namespace g2d {

ItemKind Tile::kindOf(const Item& it, const ItemTypes& types) {
    const ItemType* t = types.get(it.typeId);
    return t ? t->kind : ItemKind::Common;
}

size_t Tile::addItem(const Item& item, const ItemTypes& types) {
    const ItemKind kind = kindOf(item, types);
    if (kind == ItemKind::Ground) {
        if (!items_.empty() && kindOf(items_.front(), types) == ItemKind::Ground) {
            items_.front() = item;
            return 0;
        }
        items_.insert(items_.begin(), item);
        return 0;
    }
    // insert after the last item whose kind <= new kind
    size_t idx = 0;
    while (idx < items_.size() && kindOf(items_[idx], types) <= kind) {
        ++idx;
    }
    items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(idx), item);
    return idx;
}

bool Tile::removeItem(size_t index) {
    if (index >= items_.size()) {
        return false;
    }
    items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool Tile::shiftItem(size_t index, int delta, const ItemTypes& types) {
    if (index >= items_.size() || delta == 0) {
        return false;
    }
    const long target = static_cast<long>(index) + delta;
    if (target < 0 || target >= static_cast<long>(items_.size())) {
        return false;
    }
    if (kindOf(items_[index], types) != kindOf(items_[static_cast<size_t>(target)], types)) {
        return false;
    }
    std::swap(items_[index], items_[static_cast<size_t>(target)]);
    return true;
}

bool Tile::removeCreature(uint32_t id) {
    auto it = std::find(creatures_.begin(), creatures_.end(), id);
    if (it == creatures_.end()) {
        return false;
    }
    creatures_.erase(it);
    return true;
}

const Item* Tile::ground() const {
    return items_.empty() ? nullptr : &items_.front();
}

bool Tile::hasGround(const ItemTypes& types) const {
    return !items_.empty() && kindOf(items_.front(), types) == ItemKind::Ground;
}

bool Tile::hasBlockingItem(const ItemTypes& types) const {
    for (auto& it : items_) {
        const ItemType* t = types.get(it.typeId);
        if (t && t->blocking) {
            return true;
        }
    }
    return false;
}

bool Tile::isWalkable(const ItemTypes& types) const {
    return hasGround(types) && !hasBlockingItem(types) && !(flags & TILE_BLOCK_PATH);
}

int Tile::elevation(const ItemTypes& types) const {
    int e = 0;
    for (auto& it : items_) {
        if (const ItemType* t = types.get(it.typeId)) {
            e += t->elevation;
        }
    }
    return std::min(e, 24);
}

const Item* Tile::transitionItem() const {
    for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
        if (it->transition && it->transition->type != TransitionType::None) {
            return &*it;
        }
    }
    return nullptr;
}

const Item* Tile::actionItem() const {
    for (auto it = items_.rbegin(); it != items_.rend(); ++it) {
        if (it->actionId) {
            return &*it;
        }
    }
    return nullptr;
}

}  // namespace g2d
