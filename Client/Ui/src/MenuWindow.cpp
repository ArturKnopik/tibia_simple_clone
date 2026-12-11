#include "ui/MenuWindow.h"

#include "Gui/Button.h"
#include "ui/UiLayout.h"

namespace g2d::ui {

MenuWindow::MenuWindow() : gui::Window("Menu")
{
	setDraggable(false); // docked in the side panel
	setAnchor(gui::Anchor::BottomRight, {-SCREEN_MARGIN, -SCREEN_MARGIN});
	addButton("Inventory (I)", onInventory);
	addButton("Settings (F10)", onSettings);
	addButton("Logout", onLogout);
	setSize({WIDTH, CONTENT_TOP + float(m_buttonCount) * (BUTTON_HEIGHT + BUTTON_SPACING) + BUTTON_SPACING});
}

// The button calls whatever `action` holds when clicked, so callbacks can be assigned after construction.
void MenuWindow::addButton(const char* text, std::function<void()>& action)
{
	auto& button = add<gui::Button>(text, [&action] {
		if (action) {
			action();
		}
	});
	button.setPosition({CONTENT_PADDING, CONTENT_TOP + float(m_buttonCount) * (BUTTON_HEIGHT + BUTTON_SPACING)});
	button.setSize({WIDTH - 2.f * CONTENT_PADDING, BUTTON_HEIGHT});
	++m_buttonCount;
}

} // namespace g2d::ui
