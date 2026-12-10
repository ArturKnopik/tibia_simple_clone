#include "Gui/Panel.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

void Panel::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	switch (m_style) {
		case PanelStyle::Raised:
			drawBevel(context.target, rectangle, m_color.value_or(theme.panel), theme.light, theme.dark);
			break;
		case PanelStyle::Sunken:
			drawBevel(context.target, rectangle, m_color.value_or(theme.input), theme.dark, theme.light);
			break;
		case PanelStyle::Flat:
			fillRect(context.target, rectangle, m_color.value_or(theme.panel));
			break;
		case PanelStyle::None:
			break;
	}
}

} // namespace g2d::gui
