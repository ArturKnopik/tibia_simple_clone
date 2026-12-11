#pragma once
#include "Core/Position.h"
#include "Item/Item.h"

#include <cstdint>
#include <vector>

namespace g2d {

enum TileFlags : uint8_t
{
	TILE_NONE = 0,
	TILE_PROTECTION_ZONE = 1 << 0,
	TILE_NO_LOGOUT = 1 << 1,
	TILE_BLOCK_PATH = 1 << 2, // invisible collision (editor-painted)
};

// A single world tile holding a deterministic stack of items plus the creatures standing on it.
// Item order invariant: items are sorted by ItemKind (Ground, Border, Bottom, Common, Top);
// inside a kind they keep insertion order (last = drawn on top / interacted first).
class Tile
{
public:
	Tile() = default;
	explicit Tile(Position position) : m_position(position) {}

	const Position& position() const { return m_position; }
	void setPosition(Position position) { m_position = position; }

	const std::vector<Item>& items() const { return m_items; }
	std::vector<Item>& itemsMutable() { return m_items; }
	const std::vector<uint32_t>& creatures() const { return m_creatures; }

	uint8_t flags = TILE_NONE;

	// Inserts respecting the stack order; ground replaces an existing ground. Returns stack index.
	size_t addItem(const Item& item, const ItemTypes& types);
	// Adds a world item: stackable items first fill existing stacks of the same type (top-most first),
	// the rest becomes new stacks of at most maxStack. Fails without changes when more than `maxItems`
	// entries would be needed.
	bool addItemStacked(Item item, const ItemTypes& types, size_t maxItems);
	// Number of new entries addItemStacked would create for the item.
	size_t newStacksNeeded(const Item& item, const ItemTypes& types) const;
	bool removeItem(size_t index);
	// Removes up to `count` from the item at index (the entry goes away at 0). Returns the amount removed.
	uint16_t removeItemCount(size_t index, uint16_t count);
	// Removes `count` items of a type from the top-most entries down. Returns the amount removed.
	uint16_t removeItemsOfType(uint16_t typeId, uint16_t count);
	// Moves item inside its own layer by delta (-1 down / +1 up). Returns false if not possible.
	bool shiftItem(size_t index, int delta, const ItemTypes& types);
	void clearItems() { m_items.clear(); }

	void addCreature(uint32_t id) { m_creatures.push_back(id); }
	bool removeCreature(uint32_t id);
	bool hasCreatures() const { return !m_creatures.empty(); }

	const Item* ground() const;
	bool hasGround(const ItemTypes& types) const;
	bool hasBlockingItem(const ItemTypes& types) const;
	// Walkable: has ground, no blocking items, not path-blocked. Creatures are checked separately.
	bool isWalkable(const ItemTypes& types) const;
	bool isFree(const ItemTypes& types) const { return isWalkable(types) && m_creatures.empty(); }
	int elevation(const ItemTypes& types) const;

	// First (top-most) item with a transition, or nullptr.
	const Item* transitionItem() const;
	// Top-most item with a non-zero action id, or nullptr.
	const Item* actionItem() const;

	bool empty() const { return m_items.empty() && m_creatures.empty() && flags == TILE_NONE; }
	bool sameContent(const Tile& other) const { return m_items == other.m_items && flags == other.flags; }

private:
	static ItemKind kindOf(const Item& item, const ItemTypes& types);

	Position m_position;
	std::vector<Item> m_items;
	std::vector<uint32_t> m_creatures;
};

} // namespace g2d
