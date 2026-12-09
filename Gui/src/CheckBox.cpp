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

void CheckBox::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	const sf::FloatRect box({r.position.x, r.position.y + (r.size.y - BOX_SIZE) / 2.f}, {BOX_SIZE, BOX_SIZE});
	drawBevel(ctx.target, box, th.input, isHovered() ? th.accent : th.dark, isHovered() ? th.accent : th.light);
	if (m_checked) {
		fillRect(ctx.target, {box.position + sf::Vector2f(3.f, 3.f), box.size - sf::Vector2f(6.f, 6.f)}, th.accent);
	}
	const sf::FloatRect label({box.position.x + BOX_SIZE + LABEL_GAP, r.position.y},
	                          {r.size.x - BOX_SIZE - LABEL_GAP, r.size.y});
	drawStringIn(ctx.target, th, m_text, label, th.textSize, isEnabled() ? th.text : th.textDisabled, Align::Left);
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
