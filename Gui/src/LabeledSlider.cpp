#include "Gui/LabeledSlider.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

LabeledSlider::LabeledSlider(std::string text, float min, float max, float step, float value, float labelWidth) :
    m_labelWidth(labelWidth)
{
	setMouseTransparent(true);
	setSize({300.f, ROW_HEIGHT});
	m_label = &add<Label>(std::move(text));
	m_slider = &add<Slider>(min, max, step, value);
}

void LabeledSlider::onLayout(sf::Vector2f)
{
	const float labelWidth = std::min(m_labelWidth, size().x);
	m_label->setPosition({0.f, 0.f});
	m_label->setSize({labelWidth, size().y});
	m_slider->setPosition({labelWidth, 0.f});
	m_slider->setSize({size().x - labelWidth, size().y});
}

} // namespace g2d::gui
