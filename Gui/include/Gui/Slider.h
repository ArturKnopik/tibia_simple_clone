#pragma once
#include "Gui/Widget.h"

#include <functional>
#include <string>

namespace g2d::gui {

// Horizontal slider for a value in [min, max] snapped to `step`. Drag or click the track, or use the wheel.
// The formatted value is shown right of the track.
class Slider : public Widget
{
public:
	static constexpr float VALUE_WIDTH = 56.f;

	Slider(float min, float max, float step, float value);
	std::function<void(float)> onChange;
	std::function<std::string(float)> format; // default: the number with up to 2 decimals
	void setValue(float value);               // clamped and snapped, no callback
	float value() const { return m_value; }
	void onDraw(const DrawContext& context) const override;
	void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
	void onMouseDrag(sf::Vector2f local) override;
	bool onMouseWheel(float delta) override;

private:
	float snap(float value) const;
	float trackWidth() const { return size().x - VALUE_WIDTH; }
	void setFromX(float x);
	void userSet(float value);
	std::string valueText() const;

	float m_minValue, m_maxValue, m_stepSize, m_value;
};

} // namespace g2d::gui
