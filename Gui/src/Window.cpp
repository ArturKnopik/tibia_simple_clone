#include "Gui/Window.h"

#include "Gui/Button.h"
#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

Window::Window(std::string title, bool closable) : m_title(std::move(title))
{
	if (!closable) {
		return;
	}
	auto& close = add<Button>("x", [this] {
		setVisible(false);
		if (onClose) {
			onClose();
		}
	});
	close.setSize({16.f, 16.f});
	close.setAnchor(Anchor::TopRight, {-3.f, 2.f});
}

sf::Vector2f Window::clampToParent(sf::Vector2f pos, sf::Vector2f parentSize) const
{
	const sf::Vector2f maxPos(std::max(0.f, parentSize.x - size().x), std::max(0.f, parentSize.y - TITLE_HEIGHT));
	return {std::clamp(pos.x, 0.f, maxPos.x), std::clamp(pos.y, 0.f, maxPos.y)};
}

void Window::onLayout(sf::Vector2f parentSize)
{
	// keep dragged windows reachable after the screen shrinks
	if (m_dragging || parentSize.x <= 0.f) {
		return;
	}
	const sf::Vector2f clamped = clampToParent(position(), parentSize);
	if (clamped != position()) {
		setPosition(clamped);
	}
}

void Window::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	drawBevel(ctx.target, r, th.panel, th.light, th.dark);
	const sf::FloatRect bar({r.position.x + 2.f, r.position.y + 2.f}, {r.size.x - 4.f, TITLE_HEIGHT - 2.f});
	fillRect(ctx.target, bar, th.titleBar);
	fillRect(ctx.target, {{bar.position.x, bar.position.y + bar.size.y}, {bar.size.x, 1.f}}, th.dark);
	drawStringIn(ctx.target, th, m_title, bar, th.textSize - 1, th.titleText, Align::Center);
}

void Window::onMousePress(sf::Vector2f local, sf::Mouse::Button button)
{
	if (m_draggable && button == sf::Mouse::Button::Left && local.y < TITLE_HEIGHT) {
		m_dragging = true;
		m_dragOffset = local;
	}
}

void Window::onMouseDrag(sf::Vector2f local)
{
	if (!m_dragging) {
		return;
	}
	const sf::Vector2f wanted = position() + local - m_dragOffset;
	setPosition(parent() ? clampToParent(wanted, parent()->size()) : wanted);
}

void Window::onMouseRelease(sf::Vector2f, sf::Mouse::Button, bool) { m_dragging = false; }

} // namespace g2d::gui
