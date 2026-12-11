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

void Button::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const bool down = isPressed() && isHovered();
	sf::FloatRect rectangle = globalBounds();
	drawBevel(context.target, rectangle, fillColor(theme), down ? theme.dark : theme.light,
	          down ? theme.light : theme.dark);
	if (down) {
		rectangle.position += {1.f, 1.f};
	}
	drawStringIn(context.target, theme, m_text, rectangle, theme.textSize,
	             isEnabled() ? theme.text : theme.textDisabled, Align::Center);
}

void Button::onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside)
{
	if (inside && button == sf::Mouse::Button::Left && onClick) {
		onClick();
	}
}

} // namespace g2d::gui
