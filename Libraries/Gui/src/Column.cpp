#include "Gui/Column.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <algorithm>

namespace g2d::gui {

Column::Column(float spacing, float padding) : m_spacing(spacing), m_padding(padding) { setMouseTransparent(true); }

float Column::preferredHeight() const
{
	float height = 2.f * m_padding;
	int visible = 0;
	for (const auto& child : children()) {
		if (child->isVisibleSelf()) {
			height += child->preferredHeight();
			++visible;
		}
	}
	return height + m_spacing * float(std::max(0, visible - 1));
}

void Column::onLayout(sf::Vector2f)
{
	const float width = std::max(0.f, size().x - 2.f * m_padding);
	float y = m_padding;
	for (const auto& child : children()) {
		if (!child->isVisibleSelf()) {
			continue;
		}
		const float height = child->preferredHeight();
		child->setPosition({m_padding, y});
		child->setSize({width, height});
		y += height + m_spacing;
	}
	setSize({size().x, preferredHeight()});
}

} // namespace g2d::gui
