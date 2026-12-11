#include "Gui/ProgressBar.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

sf::Color darker(sf::Color color, float factor)
{
	return sf::Color(uint8_t(float(color.r) * factor), uint8_t(float(color.g) * factor),
	                 uint8_t(float(color.b) * factor), color.a);
}

} // namespace

ProgressBar::ProgressBar(sf::Color fill) : m_fill(fill) { setMouseTransparent(true); }

void ProgressBar::setValue(float value) { m_value = std::clamp(value, 0.f, 1.f); }

void ProgressBar::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	drawBevel(context.target, rectangle, theme.barBackground, theme.dark, theme.light);
	const sf::FloatRect fill({rectangle.position.x + 1.f, rectangle.position.y + 1.f},
	                         {(rectangle.size.x - 2.f) * m_value, rectangle.size.y - 2.f});
	fillRect(context.target, fill, m_fill);
	fillRect(context.target, {fill.position, {fill.size.x, std::min(2.f, fill.size.y)}}, darker(m_fill, 1.25f));
	const unsigned size = std::min(theme.textSize, unsigned(std::max(8.f, rectangle.size.y - 3.f)));
	drawStringIn(context.target, theme, m_text, rectangle, size, theme.text, Align::Center);
}

} // namespace g2d::gui
