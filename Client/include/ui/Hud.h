#pragma once
#include "ui/ChatWindow.h"
#include "ui/InfoBar.h"
#include "ui/InventoryWindow.h"
#include "ui/MenuWindow.h"
#include "ui/SettingsWindow.h"
#include "ui/SidePanel.h"
#include "ui/StatusWindow.h"

namespace g2d::ui {

// The in-game screen: info bar, chat, the side panel (status, inventory, menu) and the (hidden) settings window.
class Hud : public gui::Widget
{
public:
	Hud();
	InfoBar& info() { return *m_info; }
	StatusWindow& status() { return *m_status; }
	InventoryWindow& inventory() { return *m_inventory; }
	ChatWindow& chat() { return *m_chat; }
	MenuWindow& menu() { return *m_menu; }
	SidePanel& panel() { return *m_panel; }
	SettingsWindow& settings() { return *m_settings; }

private:
	InfoBar* m_info = nullptr;
	StatusWindow* m_status = nullptr;
	InventoryWindow* m_inventory = nullptr;
	ChatWindow* m_chat = nullptr;
	MenuWindow* m_menu = nullptr;
	SidePanel* m_panel = nullptr;
	SettingsWindow* m_settings = nullptr;
};

} // namespace g2d::ui
