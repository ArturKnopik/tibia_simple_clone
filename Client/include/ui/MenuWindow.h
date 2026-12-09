#pragma once
#include "Gui/Window.h"

#include <functional>

namespace g2d::ui {

// Inventory, settings and logout buttons.
class MenuWindow : public gui::Window
{
public:
	static constexpr float WIDTH = 240.f; // same as the status window above it in the side panel

	MenuWindow();
	std::function<void()> onInventory;
	std::function<void()> onSettings;
	std::function<void()> onLogout;

private:
	void addButton(const char* text, std::function<void()>& action);

	int m_buttonCount = 0;
};

} // namespace g2d::ui
