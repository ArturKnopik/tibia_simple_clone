#pragma once

#include "Gui/Widget.h"

namespace g2d::gui {

// Stacks its visible children top to bottom, stretches them to its width and takes the height of the content.
class Column : public Widget
{
public:
	explicit Column(float spacing = 4.f, float padding = 0.f);
	float preferredHeight() const override;
	void onLayout(sf::Vector2f parentSize) override;

private:
	float m_spacing;
	float m_padding;
};

} // namespace g2d::gui
