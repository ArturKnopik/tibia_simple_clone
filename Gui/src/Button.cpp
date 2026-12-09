#include "Gui/Button.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

Button::Button(std::string text, std::function<void()> click) : onClick(std::move(click)), m_text(std::move(text)) {}

sf::Color Button::fillColor(const Theme& theme) const
{
	if (!isEnabled()) {
		return theme.buttonDisabled;
	}
	if (isPressed() && isHovered()) {
		return theme.buttonPressed;
	}
	if (isHovered()) {
		return theme.buttonHover;
	}
	return theme.button;
}

void Button::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const bool down = isPressed() && isHovered();
	sf::FloatRect r = globalBounds();
	drawBevel(ctx.target, r, fillColor(th), down ? th.dark : th.light, down ? th.light : th.dark);
	if (down) {
		r.position += {1.f, 1.f};
	}
	drawStringIn(ctx.target, th, m_text, r, th.textSize, isEnabled() ? th.text : th.textDisabled, Align::Center);
}

void Button::onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside)
{
	if (inside && button == sf::Mouse::Button::Left && onClick) {
		onClick();
	}
}

} // namespace g2d::gui
