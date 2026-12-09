#pragma once
#include "Gui/ItemSlot.h"
#include "Gui/Widget.h"

#include <functional>
#include <optional>
#include <vector>

namespace g2d::gui {

// Fixed grid of ItemSlots (inventories, containers). Slot callbacks are forwarded to the grid's callbacks;
// the grid takes the size of its slots.
class ItemGrid : public Widget
{
public:
	static constexpr float DEFAULT_SPACING = 4.f;

	ItemGrid(size_t slotCount, size_t columns, float slotSize = ItemSlot::DEFAULT_SIZE,
	         float spacing = DEFAULT_SPACING);

	size_t slotCount() const { return m_slots.size(); }
	size_t columns() const { return m_columns; }
	ItemSlot& slot(size_t index) { return *m_slots.at(index); }
	const ItemSlot& slot(size_t index) const { return *m_slots.at(index); }
	void setItem(size_t index, std::optional<SlotItem> item) { slot(index).setItem(item); }
	void setIconDrawer(const ItemSlot::IconDrawer& drawer);

	std::function<void(ItemSlot& from, ItemSlot& to, DragAmount amount)> onDropOnSlot;
	std::function<void(ItemSlot& from, sf::Vector2f pixel, DragAmount amount)> onDropOutside;
	std::function<void(ItemSlot& slot)> onUse;

	float preferredHeight() const override { return size().y; }

private:
	std::vector<ItemSlot*> m_slots;
	size_t m_columns;
};

} // namespace g2d::gui
