#include "Gui/ProgressBar.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

sf::Color darker(sf::Color c, float factor)
{
	return sf::Color(uint8_t(float(c.r) * factor), uint8_t(float(c.g) * factor), uint8_t(float(c.b) * factor), c.a);
}

} // namespace

ProgressBar::ProgressBar(sf::Color fill) : m_fill(fill) { setMouseTransparent(true); }

void ProgressBar::setValue(float value) { m_value = std::clamp(value, 0.f, 1.f); }

void ProgressBar::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	drawBevel(ctx.target, r, th.barBackground, th.dark, th.light);
	const sf::FloatRect fill({r.position.x + 1.f, r.position.y + 1.f}, {(r.size.x - 2.f) * m_value, r.size.y - 2.f});
	fillRect(ctx.target, fill, m_fill);
	fillRect(ctx.target, {fill.position, {fill.size.x, std::min(2.f, fill.size.y)}}, darker(m_fill, 1.25f));
	const unsigned size = std::min(th.textSize, unsigned(std::max(8.f, r.size.y - 3.f)));
	drawStringIn(ctx.target, th, m_text, r, size, th.text, Align::Center);
}

} // namespace g2d::gui
