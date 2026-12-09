#pragma once
#include "Gui/Panel.h"

namespace g2d::ui {

// Fixed column on the right edge of the screen, always visible: holds the status, inventory and menu windows.
// Its width is in GUI units, so it grows with the HUD scale; the game frame is centred in the rest.
class SidePanel : public gui::Panel
{
public:
	static constexpr float WIDTH = 260.f;

	SidePanel();
	void onLayout(sf::Vector2f parentSize) override; // full screen height
};

} // namespace g2d::ui
