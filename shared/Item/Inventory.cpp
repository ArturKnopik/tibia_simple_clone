#include "Item/Inventory.h"

#include <algorithm>

namespace g2d {

void Inventory::clear()
{
	for (auto& slot : m_slots) {
		slot.reset();
	}
}

uint16_t Inventory::capacityOf(size_t slot, const Item& item, const ItemTypes& types) const
{
	if (!isValidSlot(slot)) {
		return 0;
	}
	const uint16_t maxStack = types.maxStackOf(item.typeId);
	const auto& current = m_slots[slot];
	if (!current) {
		return std::min(item.count, maxStack);
	}
	if (maxStack <= 1 || !current->canStackWith(item) || current->count >= maxStack) {
		return 0;
	}
	return std::min<uint16_t>(item.count, uint16_t(maxStack - current->count));
}

uint16_t Inventory::addToSlot(size_t slot, Item item, const ItemTypes& types)
{
	const uint16_t accepted = capacityOf(slot, item, types);
	if (accepted == 0) {
		return item.count;
	}
	if (auto& current = m_slots[slot]) {
		current->count = uint16_t(current->count + accepted);
	} else {
		Item placed = item;
		placed.count = accepted;
		current = placed;
	}
	return uint16_t(item.count - accepted);
}

uint16_t Inventory::add(Item item, const ItemTypes& types)
{
	// existing stacks first, so items do not spread over several partial stacks
	for (size_t slot = 0; slot < m_slots.size() && item.count > 0; ++slot) {
		if (m_slots[slot]) {
			item.count = addToSlot(slot, item, types);
		}
	}
	for (size_t slot = 0; slot < m_slots.size() && item.count > 0; ++slot) {
		if (!m_slots[slot]) {
			item.count = addToSlot(slot, item, types);
		}
	}
	return item.count;
}

std::optional<Item> Inventory::take(size_t slot, uint16_t count)
{
	if (!isValidSlot(slot) || !m_slots[slot] || count == 0) {
		return std::nullopt;
	}
	Item& current = *m_slots[slot];
	Item taken = current;
	taken.count = std::min(count, current.count);
	current.count = uint16_t(current.count - taken.count);
	if (current.count == 0) {
		m_slots[slot].reset();
	}
	return taken;
}

InventoryMove Inventory::move(size_t from, size_t to, uint16_t count, const ItemTypes& types)
{
	if (!isValidSlot(from) || !isValidSlot(to) || from == to || !m_slots[from]) {
		return InventoryMove::Failed;
	}
	Item& source = *m_slots[from];
	if (count == 0 || count > source.count) {
		count = source.count;
	}
	const bool wholeStack = count == source.count;
	auto& target = m_slots[to];
	if (!target) {
		if (wholeStack) {
			target = std::move(m_slots[from]);
			m_slots[from].reset();
			return InventoryMove::Moved;
		}
		target = take(from, count);
		return InventoryMove::Split;
	}
	const uint16_t maxStack = types.maxStackOf(source.typeId);
	if (maxStack > 1 && target->canStackWith(source)) {
		if (mergeStacks(*target, source, count, maxStack) == 0) {
			return InventoryMove::Failed; // target stack is full
		}
		if (source.count == 0) {
			m_slots[from].reset();
		}
		return InventoryMove::Merged;
	}
	if (!wholeStack) {
		return InventoryMove::Failed; // a part of a stack cannot be swapped with another item
	}
	std::swap(m_slots[from], target);
	return InventoryMove::Swapped;
}

} // namespace g2d
