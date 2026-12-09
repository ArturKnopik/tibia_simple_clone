#include "Tile/Tile.h"

#include <algorithm>

namespace g2d {

ItemKind Tile::kindOf(const Item& it, const ItemTypes& types)
{
	const ItemType* t = types.get(it.typeId);
	return t ? t->kind : ItemKind::Common;
}

size_t Tile::addItem(const Item& item, const ItemTypes& types)
{
	const ItemKind kind = kindOf(item, types);
	if (kind == ItemKind::Ground) {
		if (!m_items.empty() && kindOf(m_items.front(), types) == ItemKind::Ground) {
			m_items.front() = item;
			return 0;
		}
		m_items.insert(m_items.begin(), item);
		return 0;
	}
	// insert after the last item whose kind <= new kind
	size_t idx = 0;
	while (idx < m_items.size() && kindOf(m_items[idx], types) <= kind) {
		++idx;
	}
	m_items.insert(m_items.begin() + static_cast<std::ptrdiff_t>(idx), item);
	return idx;
}

size_t Tile::newStacksNeeded(const Item& item, const ItemTypes& types) const
{
	const uint16_t maxStack = types.maxStackOf(item.typeId);
	uint32_t remaining = item.count;
	if (maxStack > 1) {
		for (const Item& existing : m_items) {
			if (existing.canStackWith(item) && existing.count < maxStack) {
				remaining -= std::min<uint32_t>(remaining, uint32_t(maxStack - existing.count));
			}
		}
	}
	return (remaining + maxStack - 1) / maxStack;
}

bool Tile::addItemStacked(Item item, const ItemTypes& types, size_t maxItems)
{
	if (item.count == 0 || m_items.size() + newStacksNeeded(item, types) > maxItems) {
		return false;
	}
	const uint16_t maxStack = types.maxStackOf(item.typeId);
	if (maxStack > 1) {
		for (auto existing = m_items.rbegin(); existing != m_items.rend() && item.count > 0; ++existing) {
			mergeStacks(*existing, item, item.count, maxStack);
		}
	}
	while (item.count > 0) {
		Item stack = item;
		stack.count = std::min(item.count, maxStack);
		item.count = uint16_t(item.count - stack.count);
		addItem(stack, types);
	}
	return true;
}

uint16_t Tile::removeItemCount(size_t index, uint16_t count)
{
	if (index >= m_items.size() || count == 0) {
		return 0;
	}
	Item& item = m_items[index];
	const uint16_t removed = std::min(count, item.count);
	item.count = uint16_t(item.count - removed);
	if (item.count == 0) {
		removeItem(index);
	}
	return removed;
}

uint16_t Tile::removeItemsOfType(uint16_t typeId, uint16_t count)
{
	uint16_t removed = 0;
	for (size_t index = m_items.size(); index-- > 0 && removed < count;) {
		if (m_items[index].typeId == typeId) {
			removed = uint16_t(removed + removeItemCount(index, uint16_t(count - removed)));
		}
	}
	return removed;
}

bool Tile::removeItem(size_t index)
{
	if (index >= m_items.size()) {
		return false;
	}
	m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(index));
	return true;
}

bool Tile::shiftItem(size_t index, int delta, const ItemTypes& types)
{
	if (index >= m_items.size() || delta == 0) {
		return false;
	}
	const long target = static_cast<long>(index) + delta;
	if (target < 0 || target >= static_cast<long>(m_items.size())) {
		return false;
	}
	if (kindOf(m_items[index], types) != kindOf(m_items[static_cast<size_t>(target)], types)) {
		return false;
	}
	std::swap(m_items[index], m_items[static_cast<size_t>(target)]);
	return true;
}

bool Tile::removeCreature(uint32_t id)
{
	auto it = std::find(m_creatures.begin(), m_creatures.end(), id);
	if (it == m_creatures.end()) {
		return false;
	}
	m_creatures.erase(it);
	return true;
}

const Item* Tile::ground() const { return m_items.empty() ? nullptr : &m_items.front(); }

bool Tile::hasGround(const ItemTypes& types) const
{
	return !m_items.empty() && kindOf(m_items.front(), types) == ItemKind::Ground;
}

bool Tile::hasBlockingItem(const ItemTypes& types) const
{
	for (auto& it : m_items) {
		const ItemType* t = types.get(it.typeId);
		if (t && t->blocking) {
			return true;
		}
	}
	return false;
}

bool Tile::isWalkable(const ItemTypes& types) const
{
	return hasGround(types) && !hasBlockingItem(types) && !(flags & TILE_BLOCK_PATH);
}

int Tile::elevation(const ItemTypes& types) const
{
	int e = 0;
	for (auto& it : m_items) {
		if (const ItemType* t = types.get(it.typeId)) {
			e += t->elevation;
		}
	}
	return std::min(e, 24);
}

const Item* Tile::transitionItem() const
{
	for (auto it = m_items.rbegin(); it != m_items.rend(); ++it) {
		if (it->transition && it->transition->type != TransitionType::None) {
			return &*it;
		}
	}
	return nullptr;
}

const Item* Tile::actionItem() const
{
	for (auto it = m_items.rbegin(); it != m_items.rend(); ++it) {
		if (it->actionId) {
			return &*it;
		}
	}
	return nullptr;
}

} // namespace g2d
