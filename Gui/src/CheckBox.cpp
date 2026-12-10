#include "Gui/CheckBox.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

constexpr float BOX_SIZE = 14.f;
constexpr float LABEL_GAP = 6.f;

} // namespace

CheckBox::CheckBox(std::string text, bool checked) : m_text(std::move(text)), m_checked(checked) {}

void CheckBox::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	const sf::FloatRect box({rectangle.position.x, rectangle.position.y + (rectangle.size.y - BOX_SIZE) / 2.f},
	                        {BOX_SIZE, BOX_SIZE});
	drawBevel(context.target, box, theme.input, isHovered() ? theme.accent : theme.dark,
	          isHovered() ? theme.accent : theme.light);
	if (m_checked) {
		fillRect(context.target, {box.position + sf::Vector2f(3.f, 3.f), box.size - sf::Vector2f(6.f, 6.f)},
		         theme.accent);
	}
	const sf::FloatRect label({box.position.x + BOX_SIZE + LABEL_GAP, rectangle.position.y},
	                          {rectangle.size.x - BOX_SIZE - LABEL_GAP, rectangle.size.y});
	drawStringIn(context.target, theme, m_text, label, theme.textSize, isEnabled() ? theme.text : theme.textDisabled,
	             Align::Left);
}

void CheckBox::onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside)
{
	if (!inside || button != sf::Mouse::Button::Left) {
		return;
	}
	m_checked = !m_checked;
	if (onChange) {
		onChange(m_checked);
	}
}

} // namespace g2d::gui
