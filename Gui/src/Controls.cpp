// Value controls: CheckBox and Slider.
#include <algorithm>
#include <cmath>
#include <format>

#include "Gui/Widgets.h"

namespace g2d::gui {

namespace {

constexpr float BOX_SIZE = 14.f;
constexpr float TRACK_HEIGHT = 4.f;
constexpr float HANDLE_WIDTH = 8.f;

std::string defaultFormat(float value) {
    std::string s = std::format("{:.2f}", value);
    while (s.back() == '0') {
        s.pop_back();
    }
    if (s.back() == '.') {
        s.pop_back();
    }
    return s;
}

}  // namespace

// ------------------------------------------------------------------ CheckBox

CheckBox::CheckBox(std::string text, bool checked) : text_(std::move(text)), checked_(checked) {}

void CheckBox::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    const sf::FloatRect box({r.position.x, r.position.y + (r.size.y - BOX_SIZE) / 2.f}, {BOX_SIZE, BOX_SIZE});
    drawBevel(ctx.target, box, th.input, isHovered() ? th.accent : th.dark, isHovered() ? th.accent : th.light);
    if (checked_) {
        fillRect(ctx.target, {box.position + sf::Vector2f(3.f, 3.f), box.size - sf::Vector2f(6.f, 6.f)}, th.accent);
    }
    const sf::FloatRect label({box.position.x + BOX_SIZE + 6.f, r.position.y}, {r.size.x - BOX_SIZE - 6.f, r.size.y});
    drawStringIn(ctx.target, th, text_, label, th.textSize, isEnabled() ? th.text : th.textDisabled, Align::Left);
}

void CheckBox::onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside) {
    if (!inside || button != sf::Mouse::Button::Left) {
        return;
    }
    checked_ = !checked_;
    if (onChange) {
        onChange(checked_);
    }
}

// ------------------------------------------------------------------ Slider

Slider::Slider(float min, float max, float step, float value) : min_(min), max_(std::max(min, max)), step_(step), value_(min) {
    setValue(value);
}

float Slider::snap(float value) const {
    value = std::clamp(value, min_, max_);
    if (step_ > 0.f) {
        value = min_ + std::round((value - min_) / step_) * step_;
    }
    return std::clamp(value, min_, max_);
}

void Slider::setValue(float value) {
    value_ = snap(value);
}

void Slider::userSet(float value) {
    const float snapped = snap(value);
    if (snapped == value_) {
        return;
    }
    value_ = snapped;
    if (onChange) {
        onChange(value_);
    }
}

void Slider::setFromX(float x) {
    const float usable = std::max(1.f, trackWidth() - HANDLE_WIDTH);
    const float t = std::clamp((x - HANDLE_WIDTH / 2.f) / usable, 0.f, 1.f);
    userSet(min_ + t * (max_ - min_));
}

void Slider::onMousePress(sf::Vector2f local, sf::Mouse::Button button) {
    if (button == sf::Mouse::Button::Left) {
        setFromX(local.x);
    }
}

void Slider::onMouseDrag(sf::Vector2f local) {
    setFromX(local.x);
}

bool Slider::onMouseWheel(float delta) {
    const float step = step_ > 0.f ? step_ : (max_ - min_) / 20.f;
    userSet(value_ + (delta > 0 ? step : -step));
    return true;
}

std::string Slider::valueText() const {
    return format ? format(value_) : defaultFormat(value_);
}

void Slider::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    const float midY = r.position.y + r.size.y / 2.f;
    const float width = trackWidth();
    drawBevel(ctx.target, {{r.position.x, midY - TRACK_HEIGHT / 2.f}, {width, TRACK_HEIGHT}}, th.input, th.dark, th.light);
    const float t = max_ > min_ ? (value_ - min_) / (max_ - min_) : 0.f;
    const float handleX = r.position.x + t * (width - HANDLE_WIDTH);
    const sf::Color handle = isPressed() ? th.buttonPressed : (isHovered() ? th.buttonHover : th.button);
    drawBevel(ctx.target, {{handleX, r.position.y + 2.f}, {HANDLE_WIDTH, r.size.y - 4.f}}, handle, th.light, th.dark);
    const sf::FloatRect valueBox({r.position.x + width, r.position.y}, {VALUE_WIDTH, r.size.y});
    drawStringIn(ctx.target, th, valueText(), valueBox, th.textSize, isEnabled() ? th.text : th.textDisabled, Align::Right);
}

}  // namespace g2d::gui
