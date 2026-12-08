#include "Gui/Widget.h"

#include <algorithm>

#include "Gui/Gui.h"

namespace g2d::gui {

namespace {

sf::Vector2f anchorFactor(Anchor anchor) {
    const int i = int(anchor);
    return {float(i % 3) * 0.5f, float(i / 3) * 0.5f};
}

sf::Vector2f anchoredPosition(Anchor anchor, sf::Vector2f offset, sf::Vector2f parentSize, sf::Vector2f size) {
    const sf::Vector2f f = anchorFactor(anchor);
    return {f.x * (parentSize.x - size.x) + offset.x, f.y * (parentSize.y - size.y) + offset.y};
}

}  // namespace

Widget::~Widget() {
    clearChildren();
    if (gui_) {
        gui_->forget(this);
    }
}

// ------------------------------------------------------------------ tree

Widget& Widget::adopt(std::unique_ptr<Widget> child) {
    child->parent_ = this;
    child->setGui(gui_);
    children_.push_back(std::move(child));
    return *children_.back();
}

Widget* Widget::find(std::string_view id) {
    if (id_ == id) {
        return this;
    }
    for (auto& c : children_) {
        if (Widget* hit = c->find(id)) {
            return hit;
        }
    }
    return nullptr;
}

void Widget::setGui(Gui* gui) {
    gui_ = gui;
    for (auto& c : children_) {
        c->setGui(gui);
    }
}

void Widget::remove(Widget& child) {
    auto it = std::find_if(children_.begin(), children_.end(), [&](const auto& c) { return c.get() == &child; });
    if (it != children_.end()) {
        children_.erase(it);
    }
}

void Widget::clearChildren() {
    while (!children_.empty()) {
        children_.pop_back();
    }
}

void Widget::bringToFront() {
    if (!parent_) {
        return;
    }
    auto& siblings = parent_->children_;
    auto it = std::find_if(siblings.begin(), siblings.end(), [&](const auto& c) { return c.get() == this; });
    if (it != siblings.end()) {
        std::rotate(it, it + 1, siblings.end());
    }
}

// ------------------------------------------------------------------ geometry and state

void Widget::setPosition(sf::Vector2f position) {
    position_ = position;
    anchor_.reset();
}

void Widget::setAnchor(Anchor anchor, sf::Vector2f offset) {
    anchor_ = std::make_pair(anchor, offset);
}

sf::Vector2f Widget::globalPosition() const {
    return parent_ ? parent_->globalPosition() + position_ : position_;
}

bool Widget::contains(sf::Vector2f global) const {
    return globalBounds().contains(global);
}

bool Widget::isVisible() const {
    return visible_ && (!parent_ || parent_->isVisible());
}

bool Widget::isEnabled() const {
    return enabled_ && (!parent_ || parent_->isEnabled());
}

bool Widget::hasFocus() const {
    return gui_ && gui_->focused() == this;
}

bool Widget::isHovered() const {
    return gui_ && gui_->hovered() == this;
}

bool Widget::isPressed() const {
    return gui_ && gui_->pressed() == this;
}

void Widget::focus() {
    if (gui_) {
        gui_->setFocus(this);
    }
}

// ------------------------------------------------------------------ framework

void Widget::layout(sf::Vector2f parentSize) {
    if (fillParent_) {
        position_ = {};
        size_ = parentSize;
    } else if (anchor_) {
        position_ = anchoredPosition(anchor_->first, anchor_->second, parentSize, size_);
    }
    onLayout(parentSize);
    for (auto& c : children_) {
        c->layout(size_);
    }
}

void Widget::update(float dt) {
    if (!visible_) {
        return;
    }
    onUpdate(dt);
    for (auto& c : children_) {
        c->update(dt);
    }
}

void Widget::draw(const DrawContext& ctx) const {
    if (!visible_) {
        return;
    }
    onDraw(ctx);
    for (auto& c : children_) {
        c->draw(ctx);
    }
}

Widget* Widget::hitTest(sf::Vector2f global) {
    if (!visible_) {
        return nullptr;
    }
    for (auto it = children_.rbegin(); it != children_.rend(); ++it) {
        if (Widget* hit = (*it)->hitTest(global)) {
            return hit;
        }
    }
    if (!mouseTransparent_ && contains(global)) {
        return this;
    }
    return nullptr;
}

void Widget::collectFocusable(std::vector<Widget*>& out) {
    if (!visible_ || !enabled_) {
        return;
    }
    if (isFocusable()) {
        out.push_back(this);
    }
    for (auto& c : children_) {
        c->collectFocusable(out);
    }
}

}  // namespace g2d::gui
