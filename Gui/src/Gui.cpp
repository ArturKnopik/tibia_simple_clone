#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

namespace {

// The widget that takes keyboard focus when `w` is clicked: itself or its nearest focusable ancestor.
Widget* focusTarget(Widget* w) {
    for (; w; w = w->parent()) {
        if (w->isFocusable() && w->isEnabled()) {
            return w;
        }
    }
    return nullptr;
}

void raiseWindows(Widget* w) {
    for (; w; w = w->parent()) {
        if (w->raisesOnClick()) {
            w->bringToFront();
        }
    }
}

}  // namespace

Gui::Gui() {
    root_.gui_ = this;
    root_.setMouseTransparent(true);
}

Gui::~Gui() = default;

void Gui::setViewSize(sf::Vector2f pixels) {
    pixelSize_ = pixels;
    root_.setSize(pixels / scale_);
}

void Gui::setScale(float scale) {
    scale_ = std::clamp(scale, 0.25f, 4.f);
    setViewSize(pixelSize_);
}

void Gui::forget(const Widget* widget) {
    if (focused_ == widget) {
        focused_ = nullptr;
    }
    if (hovered_ == widget) {
        hovered_ = nullptr;
    }
    if (pressed_ == widget) {
        pressed_ = nullptr;
    }
}

// Hidden or disabled widgets must not keep the keyboard or a mouse capture.
void Gui::dropInactiveWidgets() {
    if (focused_ && (!focused_->isVisible() || !focused_->isEnabled())) {
        setFocus(nullptr);
    }
    if (pressed_ && !pressed_->isVisible()) {
        pressed_ = nullptr;
    }
    if (hovered_ && !hovered_->isVisible()) {
        hovered_ = nullptr;
    }
}

// ------------------------------------------------------------------ focus

void Gui::setFocus(Widget* widget) {
    if (widget == focused_) {
        return;
    }
    Widget* old = focused_;
    focused_ = widget;
    if (old) {
        old->onFocusChanged(false);
    }
    if (widget) {
        widget->onFocusChanged(true);
    }
}

void Gui::focusNext(bool backwards) {
    std::vector<Widget*> list;
    root_.collectFocusable(list);
    if (list.empty()) {
        return;
    }
    const auto n = std::ptrdiff_t(list.size());
    const auto it = std::find(list.begin(), list.end(), focused_);
    std::ptrdiff_t index = 0;
    if (it == list.end()) {
        index = backwards ? n - 1 : 0;
    } else {
        index = ((it - list.begin()) + (backwards ? n - 1 : 1)) % n;
    }
    setFocus(list[size_t(index)]);
}

// ------------------------------------------------------------------ events

bool Gui::handleEvent(const sf::Event& event) {
    dropInactiveWidgets();
    if (const auto* m = event.getIf<sf::Event::MouseButtonPressed>()) {
        return onMousePressed(*m);
    }
    if (const auto* m = event.getIf<sf::Event::MouseButtonReleased>()) {
        return onMouseReleased(*m);
    }
    if (const auto* m = event.getIf<sf::Event::MouseMoved>()) {
        return onMouseMoved(*m);
    }
    if (const auto* m = event.getIf<sf::Event::MouseWheelScrolled>()) {
        return onMouseWheel(*m);
    }
    if (const auto* k = event.getIf<sf::Event::KeyPressed>()) {
        return onKeyPressed(*k);
    }
    if (const auto* t = event.getIf<sf::Event::TextEntered>()) {
        return onTextEntered(*t);
    }
    if (const auto* r = event.getIf<sf::Event::Resized>()) {
        setViewSize(sf::Vector2f(r->size));
    }
    return false;
}

bool Gui::onMousePressed(const sf::Event::MouseButtonPressed& m) {
    const sf::Vector2f p = toGui(m.position);
    Widget* hit = root_.hitTest(p);
    if (!hit) {
        setFocus(nullptr);
        return false;
    }
    pressed_ = hit;
    pressedButton_ = m.button;
    raiseWindows(hit);
    setFocus(focusTarget(hit));
    if (hit->isEnabled()) {
        hit->onMousePress(p - hit->globalPosition(), m.button);
    }
    return true;
}

bool Gui::onMouseReleased(const sf::Event::MouseButtonReleased& m) {
    if (!pressed_ || m.button != pressedButton_) {
        return false;
    }
    Widget* w = pressed_;
    pressed_ = nullptr;
    const sf::Vector2f p = toGui(m.position);
    if (w->isEnabled()) {
        w->onMouseRelease(p - w->globalPosition(), m.button, w->contains(p));
    }
    return true;
}

bool Gui::onMouseMoved(const sf::Event::MouseMoved& m) {
    const sf::Vector2f p = toGui(m.position);
    hovered_ = root_.hitTest(p);
    if (!pressed_) {
        return false;
    }
    if (pressed_->isEnabled()) {
        pressed_->onMouseDrag(p - pressed_->globalPosition());
    }
    return true;
}

bool Gui::onMouseWheel(const sf::Event::MouseWheelScrolled& m) {
    Widget* hit = root_.hitTest(toGui(m.position));
    if (!hit) {
        return false;
    }
    for (Widget* w = hit; w; w = w->parent()) {
        if (w->isEnabled() && w->onMouseWheel(m.delta)) {
            break;
        }
    }
    return true;  // the wheel over a widget never reaches the game
}

bool Gui::onKeyPressed(const sf::Event::KeyPressed& k) {
    if (!focused_) {
        return false;
    }
    if (k.code == sf::Keyboard::Key::Tab) {
        focusNext(k.shift);
        return true;
    }
    return focused_->onKey(k);
}

bool Gui::onTextEntered(const sf::Event::TextEntered& t) {
    return focused_ && focused_->onText(t.unicode);
}

// ------------------------------------------------------------------ frame

void Gui::update(float dt) {
    time_ += dt;
    dropInactiveWidgets();
    root_.update(dt);
}

void Gui::draw(sf::RenderTarget& target) {
    root_.layout(root_.size());
    target.setView(sf::View(sf::FloatRect({0.f, 0.f}, root_.size())));  // scaled up to the whole target
    const DrawContext ctx{target, theme_, time_};
    root_.draw(ctx);
}

}  // namespace g2d::gui
