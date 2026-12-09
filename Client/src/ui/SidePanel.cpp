#include "ui/SidePanel.h"

namespace g2d::ui {

SidePanel::SidePanel() : gui::Panel(gui::PanelStyle::Raised)
{
	setSize({WIDTH, 0.f});
	setAnchor(gui::Anchor::TopRight);
}

void SidePanel::onLayout(sf::Vector2f parentSize) { setSize({WIDTH, parentSize.y}); }

} // namespace g2d::ui
