#include "ui/Hud.h"

namespace g2d::ui {

Hud::Hud()
{
	setFillParent(true);
	setMouseTransparent(true);
	m_info = &add<InfoBar>();
	m_chat = &add<ChatWindow>();
	m_panel = &add<SidePanel>();
	m_status = &m_panel->add<StatusWindow>();
	m_inventory = &m_panel->add<InventoryWindow>();
	m_menu = &m_panel->add<MenuWindow>();
	m_settings = &add<SettingsWindow>(); // last: drawn above the other windows
}

} // namespace g2d::ui
