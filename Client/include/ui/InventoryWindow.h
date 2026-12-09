#pragma once
#include "ClientWorld.h"
#include "Gui/ItemGrid.h"
#include "Gui/Label.h"
#include "Gui/Window.h"

#include <array>
#include <cstdint>
#include <functional>

namespace g2d::ui {

// The player's equipment (a paper doll of EQUIP_SLOT_COUNT slots) above the inventory grid, mirroring
// ClientWorld::equipment and ClientWorld::inventory. Left-drag moves items between any slots (Shift: half the stack,
// Ctrl: one item) or drops them into the world; right click uses an item (worn items are taken off, wearable ones
// put on). The window only reports what the player did; the server decides.
class InventoryWindow : public gui::Window
{
public:
	static constexpr float SLOT_SIZE = gui::ItemSlot::DEFAULT_SIZE;

	InventoryWindow();
	std::function<void(const ItemLocation& from, const ItemLocation& to, uint16_t count)> onMoveItem;
	std::function<void(const ItemLocation& from, sf::Vector2f pixel, uint16_t count)>
	    onDropOutside; // pixel: window coordinates
	std::function<void(const ItemLocation& location)> onUse;

	void setIconDrawer(const gui::ItemSlot::IconDrawer& drawer);
	void sync(const ClientWorld& world); // refreshes the slots when the inventory or equipment changed
	// The inventory or equipment slot a widget is (false for any other widget).
	bool locationOf(const gui::Widget* widget, ItemLocation& location) const;
	void toggle();

	// Items a drag of `stack` items moves: 0 = the whole stack (the server's convention).
	static uint16_t countFor(gui::DragAmount amount, uint32_t stack);

private:
	void connectSlot(gui::ItemSlot& slot);

	std::array<gui::ItemSlot*, EQUIP_SLOT_COUNT> m_equipment{};
	gui::ItemGrid* m_grid = nullptr;
	const ClientWorld* m_world = nullptr;
	uint64_t m_version = 0;
};

} // namespace g2d::ui
