#pragma once
#include "Gui/Draw.h"
#include "Gui/Widget.h"

#include <optional>
#include <string>

namespace g2d::gui {

// Static text. Mouse-transparent, so clicks go to whatever is below.
class Label : public Widget
{
public:
	explicit Label(std::string text = {}, Align align = Align::Left);
	void setText(std::string text) { m_text = std::move(text); }
	const std::string& text() const { return m_text; }
	void setColor(std::optional<sf::Color> color) { m_color = color; } // nullopt: theme text colour
	void setTextSize(unsigned size) { m_textSize = size; }             // 0: theme size
	void setAlign(Align align) { m_align = align; }
	void onDraw(const DrawContext& context) const override;

private:
	std::string m_text;
	Align m_align;
	std::optional<sf::Color> m_color;
	unsigned m_textSize = 0;
};

} // namespace g2d::gui
