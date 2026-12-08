#pragma once
#include <cstdint>
#include <vector>

#include "Core/Position.h"
#include "Item/Item.h"

namespace g2d {

enum TileFlags : uint8_t {
    TILE_NONE = 0,
    TILE_PROTECTION_ZONE = 1 << 0,
    TILE_NO_LOGOUT = 1 << 1,
    TILE_BLOCK_PATH = 1 << 2,  // invisible collision (editor-painted)
};

// A single world tile holding a deterministic stack of items plus the creatures standing on it.
// Item order invariant: items are sorted by ItemKind (Ground, Border, Bottom, Common, Top);
// inside a kind they keep insertion order (last = drawn on top / interacted first).
class Tile {
public:
    Tile() = default;
    explicit Tile(Position p) : pos_(p) {}

    const Position& position() const { return pos_; }
    void setPosition(Position p) { pos_ = p; }

    const std::vector<Item>& items() const { return items_; }
    std::vector<Item>& itemsMutable() { return items_; }
    const std::vector<uint32_t>& creatures() const { return creatures_; }

    uint8_t flags = TILE_NONE;

    // Inserts respecting the stack order; ground replaces an existing ground. Returns stack index.
    size_t addItem(const Item& item, const ItemTypes& types);
    bool removeItem(size_t index);
    // Moves item inside its own layer by delta (-1 down / +1 up). Returns false if not possible.
    bool shiftItem(size_t index, int delta, const ItemTypes& types);
    void clearItems() { items_.clear(); }

    void addCreature(uint32_t id) { creatures_.push_back(id); }
    bool removeCreature(uint32_t id);
    bool hasCreatures() const { return !creatures_.empty(); }

    const Item* ground() const;
    bool hasGround(const ItemTypes& types) const;
    bool hasBlockingItem(const ItemTypes& types) const;
    // Walkable: has ground, no blocking items, not path-blocked. Creatures are checked separately.
    bool isWalkable(const ItemTypes& types) const;
    bool isFree(const ItemTypes& types) const { return isWalkable(types) && creatures_.empty(); }
    int elevation(const ItemTypes& types) const;

    // First (top-most) item with a transition, or nullptr.
    const Item* transitionItem() const;
    // Top-most item with a non-zero action id, or nullptr.
    const Item* actionItem() const;

    bool empty() const { return items_.empty() && creatures_.empty() && flags == TILE_NONE; }
    bool sameContent(const Tile& o) const { return items_ == o.items_ && flags == o.flags; }

private:
    static ItemKind kindOf(const Item& it, const ItemTypes& types);

    Position pos_;
    std::vector<Item> items_;
    std::vector<uint32_t> creatures_;
};

}  // namespace g2d
