#include "Gui/Panel.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

void Panel::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	switch (m_style) {
		case PanelStyle::Raised:
			drawBevel(ctx.target, r, m_color.value_or(th.panel), th.light, th.dark);
			break;
		case PanelStyle::Sunken:
			drawBevel(ctx.target, r, m_color.value_or(th.input), th.dark, th.light);
			break;
		case PanelStyle::Flat:
			fillRect(ctx.target, r, m_color.value_or(th.panel));
			break;
		case PanelStyle::None:
			break;
	}
}

} // namespace g2d::gui
