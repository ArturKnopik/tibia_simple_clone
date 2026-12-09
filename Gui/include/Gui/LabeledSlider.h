#pragma once
#include "Gui/Label.h"
#include "Gui/Slider.h"
#include "Gui/Widget.h"

#include <string>

namespace g2d::gui {

// A text on the left and a slider on the right (settings rows).
class LabeledSlider : public Widget
{
public:
	static constexpr float ROW_HEIGHT = 22.f;

	LabeledSlider(std::string text, float min, float max, float step, float value, float labelWidth = 130.f);
	Slider& slider() { return *m_slider; }
	void onLayout(sf::Vector2f parentSize) override;

private:
	Label* m_label;
	Slider* m_slider;
	float m_labelWidth;
};

} // namespace g2d::gui
