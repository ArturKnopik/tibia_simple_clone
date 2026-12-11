#include "Gui/ItemGrid.h"

#include <algorithm>

namespace g2d::gui {

ItemGrid::ItemGrid(size_t slotCount, size_t columns, float slotSize, float spacing) :
    m_columns(std::max<size_t>(1, columns))
{
	setMouseTransparent(true); // the gaps between slots belong to whatever is below
	const size_t rows = (slotCount + m_columns - 1) / m_columns;
	for (size_t index = 0; index < slotCount; ++index) {
		auto& cell = add<ItemSlot>(index);
		cell.setSize({slotSize, slotSize});
		cell.setPosition(
		    {float(index % m_columns) * (slotSize + spacing), float(index / m_columns) * (slotSize + spacing)});
		cell.onDropOnSlot = [this](ItemSlot& from, ItemSlot& to, DragAmount amount) {
			if (onDropOnSlot) {
				onDropOnSlot(from, to, amount);
			}
		};
		cell.onDropOutside = [this](ItemSlot& from, sf::Vector2f pixel, DragAmount amount) {
			if (onDropOutside) {
				onDropOutside(from, pixel, amount);
			}
		};
		cell.onUse = [this](ItemSlot& used) {
			if (onUse) {
				onUse(used);
			}
		};
		m_slots.push_back(&cell);
	}
	const auto columnCount = float(std::min(slotCount, m_columns)), rowCount = float(rows);
	setSize({std::max(0.f, columnCount * (slotSize + spacing) - spacing),
	         std::max(0.f, rowCount * (slotSize + spacing) - spacing)});
}

void ItemGrid::setIconDrawer(const ItemSlot::IconDrawer& drawer)
{
	for (ItemSlot* cell : m_slots) {
		cell->setIconDrawer(drawer);
	}
}

} // namespace g2d::gui
