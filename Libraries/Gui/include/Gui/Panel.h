#pragma once
#include "Gui/Draw.h"
#include "Gui/Widget.h"

#include <optional>

namespace g2d::gui {

enum class PanelStyle
{
	Raised,
	Sunken,
	Flat,
	None
};

// Background box; also a plain container for other widgets.
class Panel : public Widget
{
public:
	explicit Panel(PanelStyle style = PanelStyle::Raised) : m_style(style) {}
	void setStyle(PanelStyle style) { m_style = style; }
	void setColor(std::optional<sf::Color> color) { m_color = color; }
	void onDraw(const DrawContext& context) const override;

private:
	PanelStyle m_style;
	std::optional<sf::Color> m_color;
};

} // namespace g2d::gui
