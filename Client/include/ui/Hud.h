#pragma once
#include "ui/HudWindows.h"
#include "ui/SettingsWindow.h"

namespace g2d::ui {

// The in-game screen: info bar, status, chat, menu and the (hidden) settings window.
class Hud : public gui::Widget {
public:
    Hud();
    InfoBar& info() { return *info_; }
    StatusWindow& status() { return *status_; }
    ChatWindow& chat() { return *chat_; }
    MenuWindow& menu() { return *menu_; }
    SettingsWindow& settings() { return *settings_; }

private:
    InfoBar* info_ = nullptr;
    StatusWindow* status_ = nullptr;
    ChatWindow* chat_ = nullptr;
    MenuWindow* menu_ = nullptr;
    SettingsWindow* settings_ = nullptr;
};

}  // namespace g2d::ui
