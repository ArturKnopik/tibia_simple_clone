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
	std::string s = std::format("{:.2f}", value);
	while (s.back() == '0') {
		s.pop_back();
	}
	if (s.back() == '.') {
		s.pop_back();
	}
	return s;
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
	const float t = std::clamp((x - HANDLE_WIDTH / 2.f) / usable, 0.f, 1.f);
	userSet(m_minValue + t * (m_maxValue - m_minValue));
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

void Slider::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	const float midY = r.position.y + r.size.y / 2.f;
	const float width = trackWidth();
	drawBevel(ctx.target, {{r.position.x, midY - TRACK_HEIGHT / 2.f}, {width, TRACK_HEIGHT}}, th.input, th.dark,
	          th.light);
	const float t = m_maxValue > m_minValue ? (m_value - m_minValue) / (m_maxValue - m_minValue) : 0.f;
	const float handleX = r.position.x + t * (width - HANDLE_WIDTH);
	const sf::Color handle = isPressed() ? th.buttonPressed : (isHovered() ? th.buttonHover : th.button);
	drawBevel(ctx.target, {{handleX, r.position.y + 2.f}, {HANDLE_WIDTH, r.size.y - 4.f}}, handle, th.light, th.dark);
	const sf::FloatRect valueBox({r.position.x + width, r.position.y}, {VALUE_WIDTH, r.size.y});
	drawStringIn(ctx.target, th, valueText(), valueBox, th.textSize, isEnabled() ? th.text : th.textDisabled,
	             Align::Right);
}

} // namespace g2d::gui
