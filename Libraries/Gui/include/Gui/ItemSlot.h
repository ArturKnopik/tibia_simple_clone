#pragma once
#include "Gui/Widget.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace g2d::gui {

// What an item slot shows: an application-defined item id and a stack size.
struct SlotItem
{
	uint32_t itemId = 0;
	uint32_t count = 1;
	bool operator==(const SlotItem&) const = default;
};

// How much of a stack a drag moves; chosen by the modifiers held when the drop happens.
enum class DragAmount
{
	All,  // no modifier
	Half, // Shift
	One,  // Ctrl
};
DragAmount dragAmountFromKeyboard();

// One inventory/container cell. Drag an item with the left button onto another slot (onDropOnSlot) or onto the
// area outside every widget (onDropOutside, e.g. the game world); the right button uses it (onUse).
// The item icon comes from the application through the icon drawer.
class ItemSlot : public Widget
{
public:
	using IconDrawer = std::function<void(sf::RenderTarget& target, uint32_t itemId, sf::FloatRect bounds)>;
	static constexpr float DEFAULT_SIZE = 36.f;
	static constexpr float DRAG_THRESHOLD = 4.f; // mouse travel (GUI units) before a press becomes a drag

	explicit ItemSlot(size_t index = 0);

	size_t index() const { return m_index; }
	void setItem(std::optional<SlotItem> item) { m_item = item; }
	const std::optional<SlotItem>& item() const { return m_item; }
	void setIconDrawer(IconDrawer drawer) { m_iconDrawer = std::move(drawer); }
	bool isDragging() const { return m_dragging; }

	std::function<void(ItemSlot& from, ItemSlot& to, DragAmount amount)> onDropOnSlot;
	std::function<void(ItemSlot& from, sf::Vector2f pixel, DragAmount amount)>
	    onDropOutside; // pixel: window coordinates
	std::function<void(ItemSlot& slot)> onUse;

	// Draws an icon with its stack size (count > 1) into `bounds`; used for slots and drag previews.
	static void drawItem(const DrawContext& context, const IconDrawer& drawer, const SlotItem& item,
	                     sf::FloatRect bounds);

	void onDraw(const DrawContext& context) const override;
	void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
	void onMouseDrag(sf::Vector2f local) override;
	void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
	void startDrag();
	void finishDrag(sf::Vector2f global);

	size_t m_index;
	std::optional<SlotItem> m_item;
	IconDrawer m_iconDrawer;
	sf::Vector2f m_pressPosition;
	bool m_pressed = false;
	bool m_dragging = false;
};

} // namespace g2d::gui
