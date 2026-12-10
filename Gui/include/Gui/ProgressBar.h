#pragma once
#include "Gui/Widget.h"

#include <string>

namespace g2d::gui {

// Horizontal bar showing a 0..1 value with an optional centred caption.
class ProgressBar : public Widget
{
public:
	explicit ProgressBar(sf::Color fill = sf::Color(190, 30, 30));
	void setValue(float value);
	float value() const { return m_value; }
	void setFillColor(sf::Color color) { m_fill = color; }
	void setText(std::string text) { m_text = std::move(text); }
	void onDraw(const DrawContext& context) const override;

private:
	float m_value = 0.f;
	sf::Color m_fill;
	std::string m_text;
};

} // namespace g2d::gui
