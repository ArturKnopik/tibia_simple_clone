#include "Gui/ItemSlot.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <SFML/Window/Keyboard.hpp>
#include <cmath>
#include <string>

namespace g2d::gui {

namespace {

constexpr float ICON_PADDING = 2.f;
constexpr float COUNT_MARGIN = 2.f;
constexpr float COUNT_HEIGHT = 12.f;
constexpr unsigned COUNT_TEXT_SIZE = 11;

// The slot under a GUI point, or nullptr (another widget or nothing).
ItemSlot* slotAt(Widget& root, sf::Vector2f global)
{
	for (Widget* widget = root.hitTest(global); widget; widget = widget->parent()) {
		if (auto* slot = dynamic_cast<ItemSlot*>(widget)) {
			return slot;
		}
	}
	return nullptr;
}

} // namespace

DragAmount dragAmountFromKeyboard()
{
	using Key = sf::Keyboard::Key;
	if (sf::Keyboard::isKeyPressed(Key::LControl) || sf::Keyboard::isKeyPressed(Key::RControl)) {
		return DragAmount::One;
	}
	if (sf::Keyboard::isKeyPressed(Key::LShift) || sf::Keyboard::isKeyPressed(Key::RShift)) {
		return DragAmount::Half;
	}
	return DragAmount::All;
}

ItemSlot::ItemSlot(size_t index) : m_index(index) { setSize({DEFAULT_SIZE, DEFAULT_SIZE}); }

void ItemSlot::drawItem(const DrawContext& context, const IconDrawer& drawer, const SlotItem& item,
                        sf::FloatRect bounds)
{
	const sf::FloatRect icon({bounds.position.x + ICON_PADDING, bounds.position.y + ICON_PADDING},
	                         {bounds.size.x - 2 * ICON_PADDING, bounds.size.y - 2 * ICON_PADDING});
	if (drawer) {
		drawer(context.target, item.itemId, icon);
	}
	if (item.count > 1) {
		const sf::FloatRect countArea(
		    {bounds.position.x, bounds.position.y + bounds.size.y - COUNT_HEIGHT - COUNT_MARGIN},
		    {bounds.size.x - COUNT_MARGIN, COUNT_HEIGHT});
		drawStringIn(context.target, context.theme, std::to_string(item.count), countArea, COUNT_TEXT_SIZE,
		             context.theme.text, Align::Right);
	}
}

void ItemSlot::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect bounds = globalBounds();
	const bool highlighted = isHovered() || (gui() && gui()->isDragging() && contains(gui()->mousePosition()));
	drawBevel(context.target, bounds, theme.input, highlighted ? theme.accent : theme.dark,
	          highlighted ? theme.accent : theme.light);
	if (m_item && !m_dragging) {
		drawItem(context, m_iconDrawer, *m_item, bounds);
	}
}

void ItemSlot::onMousePress(sf::Vector2f local, sf::Mouse::Button button)
{
	if (button == sf::Mouse::Button::Right) {
		if (m_item && onUse) {
			onUse(*this);
		}
		return;
	}
	if (button == sf::Mouse::Button::Left && m_item) {
		m_pressed = true;
		m_pressPosition = local;
	}
}

void ItemSlot::onMouseDrag(sf::Vector2f local)
{
	if (m_pressed && !m_dragging &&
	    std::hypot(local.x - m_pressPosition.x, local.y - m_pressPosition.y) >= DRAG_THRESHOLD) {
		startDrag();
	}
}

void ItemSlot::startDrag()
{
	if (!m_item || !gui()) {
		return;
	}
	m_dragging = true;
	const SlotItem dragged = *m_item;
	const IconDrawer drawer = m_iconDrawer;
	const sf::Vector2f size = this->size();
	gui()->setDragPreview([dragged, drawer, size](const DrawContext& context, sf::Vector2f mouse) {
		drawItem(context, drawer, dragged, sf::FloatRect(mouse - size / 2.f, size));
	});
}

void ItemSlot::onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool)
{
	if (button != sf::Mouse::Button::Left) {
		return;
	}
	const bool wasDragging = m_dragging;
	m_pressed = false;
	m_dragging = false;
	if (gui()) {
		gui()->clearDragPreview();
	}
	if (wasDragging) {
		finishDrag(globalPosition() + local);
	}
}

void ItemSlot::finishDrag(sf::Vector2f global)
{
	Gui* owner = gui();
	if (!owner || !m_item) {
		return;
	}
	const DragAmount amount = dragAmountFromKeyboard();
	if (ItemSlot* target = slotAt(owner->root(), global)) {
		if (target != this && onDropOnSlot) {
			onDropOnSlot(*this, *target, amount);
		}
		return;
	}
	if (!owner->root().hitTest(global) && onDropOutside) { // dropped on no widget at all
		onDropOutside(*this, owner->toPixel(global), amount);
	}
}

} // namespace g2d::gui
