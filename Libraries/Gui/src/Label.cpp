#include "Gui/Label.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

unsigned sizeOr(unsigned size, const Theme& theme) { return size ? size : theme.textSize; }

} // namespace

Label::Label(std::string text, Align align) : m_text(std::move(text)), m_align(align) { setMouseTransparent(true); }

void Label::onDraw(const DrawContext& context) const
{
	const sf::Color color = isEnabled() ? m_color.value_or(context.theme.text) : context.theme.textDisabled;
	drawStringIn(context.target, context.theme, m_text, globalBounds(), sizeOr(m_textSize, context.theme), color,
	             m_align);
}

} // namespace g2d::gui
