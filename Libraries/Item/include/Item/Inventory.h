#pragma once
#include "Item/Item.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace g2d {

constexpr size_t INVENTORY_SLOT_COUNT = 20;
constexpr size_t INVENTORY_COLUMNS = 5;

// Result of moving (part of) a stack between two inventory slots.
enum class InventoryMove : uint8_t
{
	Failed,  // nothing changed (empty source, same slot, incompatible target for a partial move)
	Moved,   // the whole stack went into an empty slot
	Split,   // part of the stack went into an empty slot
	Merged,  // items joined a stack of the same type (possibly only partly, when the target got full)
	Swapped, // the whole stack traded places with a different item
};

// Fixed number of slots, each empty or holding one item / stack. Stack sizes are limited by ItemTypes.
class Inventory
{
public:
	explicit Inventory(size_t slotCount = INVENTORY_SLOT_COUNT) : m_slots(slotCount) {}

	size_t slotCount() const { return m_slots.size(); }
	bool isValidSlot(size_t slot) const { return slot < m_slots.size(); }
	const std::optional<Item>& slot(size_t slot) const { return m_slots.at(slot); }
	void setSlot(size_t slot, std::optional<Item> item) { m_slots.at(slot) = std::move(item); }
	void clear();

	// Puts the item into existing stacks first, then into free slots. Returns how many did not fit.
	uint16_t add(Item item, const ItemTypes& types);
	// Puts up to item.count into one slot (empty or a stack of the same type). Returns how many did not fit.
	uint16_t addToSlot(size_t slot, Item item, const ItemTypes& types);
	// How many of the item addToSlot would accept.
	uint16_t capacityOf(size_t slot, const Item& item, const ItemTypes& types) const;
	// Removes up to `count` from a slot and returns them (nullopt for an empty slot).
	std::optional<Item> take(size_t slot, uint16_t count);
	// Moves `count` items (0 or more than the stack = whole stack) from one slot to another.
	InventoryMove move(size_t from, size_t to, uint16_t count, const ItemTypes& types);

private:
	std::vector<std::optional<Item>> m_slots;
};

} // namespace g2d
