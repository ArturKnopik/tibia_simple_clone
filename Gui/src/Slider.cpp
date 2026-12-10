#include "Gui/Slider.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace g2d::gui {

namespace {

constexpr float TRACK_HEIGHT = 4.f;
constexpr float HANDLE_WIDTH = 8.f;

std::string defaultFormat(float value)
{
	std::string text = std::format("{:.2f}", value);
	while (text.back() == '0') {
		text.pop_back();
	}
	if (text.back() == '.') {
		text.pop_back();
	}
	return text;
}

} // namespace

Slider::Slider(float min, float max, float step, float value) :
    m_minValue(min), m_maxValue(std::max(min, max)), m_stepSize(step), m_value(min)
{
	setValue(value);
}

float Slider::snap(float value) const
{
	value = std::clamp(value, m_minValue, m_maxValue);
	if (m_stepSize > 0.f) {
		value = m_minValue + std::round((value - m_minValue) / m_stepSize) * m_stepSize;
	}
	return std::clamp(value, m_minValue, m_maxValue);
}

void Slider::setValue(float value) { m_value = snap(value); }

void Slider::userSet(float value)
{
	const float snapped = snap(value);
	if (snapped == m_value) {
		return;
	}
	m_value = snapped;
	if (onChange) {
		onChange(m_value);
	}
}

void Slider::setFromX(float x)
{
	const float usable = std::max(1.f, trackWidth() - HANDLE_WIDTH);
	const float fraction = std::clamp((x - HANDLE_WIDTH / 2.f) / usable, 0.f, 1.f);
	userSet(m_minValue + fraction * (m_maxValue - m_minValue));
}

void Slider::onMousePress(sf::Vector2f local, sf::Mouse::Button button)
{
	if (button == sf::Mouse::Button::Left) {
		setFromX(local.x);
	}
}

void Slider::onMouseDrag(sf::Vector2f local) { setFromX(local.x); }

bool Slider::onMouseWheel(float delta)
{
	const float step = m_stepSize > 0.f ? m_stepSize : (m_maxValue - m_minValue) / 20.f;
	userSet(m_value + (delta > 0 ? step : -step));
	return true;
}

std::string Slider::valueText() const { return format ? format(m_value) : defaultFormat(m_value); }

void Slider::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	const float midY = rectangle.position.y + rectangle.size.y / 2.f;
	const float width = trackWidth();
	drawBevel(context.target, {{rectangle.position.x, midY - TRACK_HEIGHT / 2.f}, {width, TRACK_HEIGHT}}, theme.input,
	          theme.dark, theme.light);
	const float fraction = m_maxValue > m_minValue ? (m_value - m_minValue) / (m_maxValue - m_minValue) : 0.f;
	const float handleX = rectangle.position.x + fraction * (width - HANDLE_WIDTH);
	const sf::Color handle = isPressed() ? theme.buttonPressed : (isHovered() ? theme.buttonHover : theme.button);
	drawBevel(context.target, {{handleX, rectangle.position.y + 2.f}, {HANDLE_WIDTH, rectangle.size.y - 4.f}}, handle,
	          theme.light, theme.dark);
	const sf::FloatRect valueBox({rectangle.position.x + width, rectangle.position.y}, {VALUE_WIDTH, rectangle.size.y});
	drawStringIn(context.target, theme, valueText(), valueBox, theme.textSize,
	             isEnabled() ? theme.text : theme.textDisabled, Align::Right);
}

} // namespace g2d::gui
