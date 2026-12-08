// Layout helpers: Column, LabeledSlider.
#include <algorithm>

#include "Gui/Widgets.h"

namespace g2d::gui {

// ------------------------------------------------------------------ Column

Column::Column(float spacing, float padding) : spacing_(spacing), padding_(padding) {
    setMouseTransparent(true);
}

float Column::preferredHeight() const {
    float height = 2.f * padding_;
    int visible = 0;
    for (const auto& c : children()) {
        if (c->isVisibleSelf()) {
            height += c->preferredHeight();
            ++visible;
        }
    }
    return height + spacing_ * float(std::max(0, visible - 1));
}

void Column::onLayout(sf::Vector2f) {
    const float width = std::max(0.f, size().x - 2.f * padding_);
    float y = padding_;
    for (const auto& c : children()) {
        if (!c->isVisibleSelf()) {
            continue;
        }
        const float height = c->preferredHeight();
        c->setPosition({padding_, y});
        c->setSize({width, height});
        y += height + spacing_;
    }
    setSize({size().x, preferredHeight()});
}

// ------------------------------------------------------------------ LabeledSlider

LabeledSlider::LabeledSlider(std::string text, float min, float max, float step, float value, float labelWidth) : labelWidth_(labelWidth) {
    setMouseTransparent(true);
    setSize({300.f, ROW_HEIGHT});
    label_ = &add<Label>(std::move(text));
    slider_ = &add<Slider>(min, max, step, value);
}

void LabeledSlider::onLayout(sf::Vector2f) {
    const float labelWidth = std::min(labelWidth_, size().x);
    label_->setPosition({0.f, 0.f});
    label_->setSize({labelWidth, size().y});
    slider_->setPosition({labelWidth, 0.f});
    slider_->setSize({size().x - labelWidth, size().y});
}

}  // namespace g2d::gui
