#include "ui/InventoryWindow.h"

#include "ui/UiLayout.h"

#include <algorithm>

namespace g2d::ui {

namespace {

constexpr float INVENTORY_TOP = SCREEN_MARGIN + 132.f; // below the status window
constexpr float SLOT_STEP = InventoryWindow::SLOT_SIZE + gui::ItemGrid::DEFAULT_SPACING;

// Paper doll: column and row of each equipment slot (EquipSlot order) in a 3 x 4 layout.
//   necklace head   .
//   weapon   body   shield
//   ring     legs   .
//   .        feet   .
constexpr std::array<std::pair<int, int>, EQUIP_SLOT_COUNT> kDollCells = {{
    {1, 0}, // head
    {0, 0}, // necklace
    {1, 1}, // body
    {0, 1}, // weapon
    {2, 1}, // shield
    {1, 2}, // legs
    {1, 3}, // feet
    {0, 2}, // ring
}};
constexpr int DOLL_ROWS = 4;

std::optional<gui::SlotItem> shown(const std::optional<Item>& item)
{
	return item ? std::optional<gui::SlotItem>(gui::SlotItem{item->typeId, item->count}) : std::nullopt;
}

} // namespace

InventoryWindow::InventoryWindow() : gui::Window("Inventory", true)
{
	m_grid = &add<gui::ItemGrid>(INVENTORY_SLOT_COUNT, INVENTORY_COLUMNS, SLOT_SIZE);
	const float gridWidth = m_grid->size().x;
	const float dollLeft = CONTENT_PADDING + (gridWidth - 3.f * SLOT_STEP + gui::ItemGrid::DEFAULT_SPACING) / 2.f;
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		auto& widget = add<gui::ItemSlot>(slot);
		widget.setSize({SLOT_SIZE, SLOT_SIZE});
		widget.setPosition({dollLeft + float(kDollCells[slot].first) * SLOT_STEP,
		                    CONTENT_TOP + float(kDollCells[slot].second) * SLOT_STEP});
		connectSlot(widget);
		m_equipment[slot] = &widget;
	}
	const float gridTop = CONTENT_TOP + float(DOLL_ROWS) * SLOT_STEP + CONTENT_PADDING;
	m_grid->setPosition({CONTENT_PADDING, gridTop});
	setSize({gridWidth + 2.f * CONTENT_PADDING, gridTop + m_grid->size().y + CONTENT_PADDING});
	setDraggable(false); // docked in the side panel
	setAnchor(gui::Anchor::TopRight, {-SCREEN_MARGIN, INVENTORY_TOP});
	for (size_t index = 0; index < m_grid->slotCount(); ++index) {
		connectSlot(m_grid->slot(index));
	}
}

void InventoryWindow::connectSlot(gui::ItemSlot& slot)
{
	slot.onDropOnSlot = [this](gui::ItemSlot& from, gui::ItemSlot& to, gui::DragAmount amount) {
		ItemLocation source, target;
		if (from.item() && locationOf(&from, source) && locationOf(&to, target) && onMoveItem) {
			onMoveItem(source, target, countFor(amount, from.item()->count));
		}
	};
	slot.onDropOutside = [this](gui::ItemSlot& from, sf::Vector2f pixel, gui::DragAmount amount) {
		ItemLocation source;
		if (from.item() && locationOf(&from, source) && onDropOutside) {
			onDropOutside(source, pixel, countFor(amount, from.item()->count));
		}
	};
	slot.onUse = [this](gui::ItemSlot& used) {
		ItemLocation location;
		if (used.item() && locationOf(&used, location) && onUse) {
			onUse(location);
		}
	};
}

void InventoryWindow::setIconDrawer(const gui::ItemSlot::IconDrawer& drawer)
{
	m_grid->setIconDrawer(drawer);
	for (gui::ItemSlot* slot : m_equipment) {
		slot->setIconDrawer(drawer);
	}
}

uint16_t InventoryWindow::countFor(gui::DragAmount amount, uint32_t stack)
{
	switch (amount) {
		case gui::DragAmount::One:
			return 1;
		case gui::DragAmount::Half:
			return uint16_t(std::clamp<uint32_t>(stack / 2, 1, UINT16_MAX));
		case gui::DragAmount::All:
			break;
	}
	return 0;
}

void InventoryWindow::sync(const ClientWorld& world)
{
	if (m_world == &world && m_version == world.inventoryVersion) {
		return;
	}
	m_world = &world;
	m_version = world.inventoryVersion;
	for (size_t index = 0; index < m_grid->slotCount(); ++index) {
		m_grid->setItem(index, world.inventory.isValidSlot(index) ? shown(world.inventory.slot(index)) : std::nullopt);
	}
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		m_equipment[slot]->setItem(shown(world.equipment.slot(static_cast<EquipSlot>(slot))));
	}
}

bool InventoryWindow::locationOf(const gui::Widget* widget, ItemLocation& location) const
{
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (m_equipment[slot] == widget) {
			location = ItemLocation::equipment(static_cast<EquipSlot>(slot));
			return true;
		}
	}
	for (size_t index = 0; index < m_grid->slotCount(); ++index) {
		if (&m_grid->slot(index) == widget) {
			location = ItemLocation::inventory(uint8_t(index));
			return true;
		}
	}
	return false;
}

void InventoryWindow::toggle()
{
	setVisible(!isVisibleSelf());
	if (isVisibleSelf()) {
		bringToFront();
	}
}

} // namespace g2d::ui
