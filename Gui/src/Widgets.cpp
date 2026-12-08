// Simple widgets: Label, Panel, Button, ProgressBar, Window.
#include <algorithm>

#include "Gui/Gui.h"
#include "Gui/Widgets.h"

namespace g2d::gui {

namespace {

unsigned sizeOr(unsigned size, const Theme& theme) {
    return size ? size : theme.textSize;
}

sf::Color darker(sf::Color c, float factor) {
    return sf::Color(uint8_t(float(c.r) * factor), uint8_t(float(c.g) * factor), uint8_t(float(c.b) * factor), c.a);
}

}  // namespace

// ------------------------------------------------------------------ Label

Label::Label(std::string text, Align align) : text_(std::move(text)), align_(align) {
    setMouseTransparent(true);
}

void Label::onDraw(const DrawContext& ctx) const {
    const sf::Color color = isEnabled() ? color_.value_or(ctx.theme.text) : ctx.theme.textDisabled;
    drawStringIn(ctx.target, ctx.theme, text_, globalBounds(), sizeOr(textSize_, ctx.theme), color, align_);
}

// ------------------------------------------------------------------ Panel

void Panel::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    switch (style_) {
        case PanelStyle::Raised:
            drawBevel(ctx.target, r, color_.value_or(th.panel), th.light, th.dark);
            break;
        case PanelStyle::Sunken:
            drawBevel(ctx.target, r, color_.value_or(th.input), th.dark, th.light);
            break;
        case PanelStyle::Flat:
            fillRect(ctx.target, r, color_.value_or(th.panel));
            break;
        case PanelStyle::None:
            break;
    }
}

// ------------------------------------------------------------------ Button

Button::Button(std::string text, std::function<void()> click) : onClick(std::move(click)), text_(std::move(text)) {}

sf::Color Button::fillColor(const Theme& theme) const {
    if (!isEnabled()) {
        return theme.buttonDisabled;
    }
    if (isPressed() && isHovered()) {
        return theme.buttonPressed;
    }
    if (isHovered()) {
        return theme.buttonHover;
    }
    return theme.button;
}

void Button::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const bool down = isPressed() && isHovered();
    sf::FloatRect r = globalBounds();
    drawBevel(ctx.target, r, fillColor(th), down ? th.dark : th.light, down ? th.light : th.dark);
    if (down) {
        r.position += {1.f, 1.f};
    }
    drawStringIn(ctx.target, th, text_, r, th.textSize, isEnabled() ? th.text : th.textDisabled, Align::Center);
}

void Button::onMouseRelease(sf::Vector2f, sf::Mouse::Button button, bool inside) {
    if (inside && button == sf::Mouse::Button::Left && onClick) {
        onClick();
    }
}

// ------------------------------------------------------------------ ProgressBar

ProgressBar::ProgressBar(sf::Color fill) : fill_(fill) {
    setMouseTransparent(true);
}

void ProgressBar::setValue(float value) {
    value_ = std::clamp(value, 0.f, 1.f);
}

void ProgressBar::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    drawBevel(ctx.target, r, th.barBackground, th.dark, th.light);
    const sf::FloatRect fill({r.position.x + 1.f, r.position.y + 1.f}, {(r.size.x - 2.f) * value_, r.size.y - 2.f});
    fillRect(ctx.target, fill, fill_);
    fillRect(ctx.target, {fill.position, {fill.size.x, std::min(2.f, fill.size.y)}}, darker(fill_, 1.25f));
    const unsigned size = std::min(th.textSize, unsigned(std::max(8.f, r.size.y - 3.f)));
    drawStringIn(ctx.target, th, text_, r, size, th.text, Align::Center);
}

// ------------------------------------------------------------------ Window

Window::Window(std::string title, bool closable) : title_(std::move(title)) {
    if (!closable) {
        return;
    }
    auto& close = add<Button>("x", [this] {
        setVisible(false);
        if (onClose) {
            onClose();
        }
    });
    close.setSize({16.f, 16.f});
    close.setAnchor(Anchor::TopRight, {-3.f, 2.f});
}

sf::Vector2f Window::clampToParent(sf::Vector2f pos, sf::Vector2f parentSize) const {
    const sf::Vector2f maxPos(std::max(0.f, parentSize.x - size().x), std::max(0.f, parentSize.y - TITLE_HEIGHT));
    return {std::clamp(pos.x, 0.f, maxPos.x), std::clamp(pos.y, 0.f, maxPos.y)};
}

void Window::onLayout(sf::Vector2f parentSize) {
    // keep dragged windows reachable after the screen shrinks
    if (dragging_ || parentSize.x <= 0.f) {
        return;
    }
    const sf::Vector2f clamped = clampToParent(position(), parentSize);
    if (clamped != position()) {
        setPosition(clamped);
    }
}

void Window::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    drawBevel(ctx.target, r, th.panel, th.light, th.dark);
    const sf::FloatRect bar({r.position.x + 2.f, r.position.y + 2.f}, {r.size.x - 4.f, TITLE_HEIGHT - 2.f});
    fillRect(ctx.target, bar, th.titleBar);
    fillRect(ctx.target, {{bar.position.x, bar.position.y + bar.size.y}, {bar.size.x, 1.f}}, th.dark);
    drawStringIn(ctx.target, th, title_, bar, th.textSize - 1, th.titleText, Align::Center);
}

void Window::onMousePress(sf::Vector2f local, sf::Mouse::Button button) {
    if (draggable_ && button == sf::Mouse::Button::Left && local.y < TITLE_HEIGHT) {
        dragging_ = true;
        grab_ = local;
    }
}

void Window::onMouseDrag(sf::Vector2f local) {
    if (!dragging_) {
        return;
    }
    const sf::Vector2f wanted = position() + local - grab_;
    setPosition(parent() ? clampToParent(wanted, parent()->size()) : wanted);
}

void Window::onMouseRelease(sf::Vector2f, sf::Mouse::Button, bool) {
    dragging_ = false;
}

}  // namespace g2d::gui
