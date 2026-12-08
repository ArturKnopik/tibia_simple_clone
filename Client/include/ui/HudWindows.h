#pragma once
// Small HUD components: info bar, status (health/experience), chat and the menu window.
#include <cstdint>
#include <functional>
#include <string>

#include "ClientWorld.h"
#include "Gui/Widgets.h"

namespace g2d::ui {

// Two text lines in the top-left corner (status line and key help).
class InfoBar : public gui::Widget {
public:
    InfoBar();
    void setInfo(const std::string& text) { info_->setText(text); }
    void setHelp(const std::string& text) { help_->setText(text); }

private:
    gui::Label* info_ = nullptr;
    gui::Label* help_ = nullptr;
};

// Health and experience bars with the level.
class StatusWindow : public gui::Window {
public:
    static constexpr float WIDTH = 240.f;

    StatusWindow();
    void update(const PlayerStats& stats);

private:
    gui::ProgressBar& addBar(sf::Color color, float y, float height);

    gui::ProgressBar* health_ = nullptr;
    gui::ProgressBar* experience_ = nullptr;
    gui::Label* level_ = nullptr;
};

// Chat history and the input line.
class ChatWindow : public gui::Window {
public:
    static constexpr float WIDTH = 460.f;
    static constexpr float HEIGHT = 210.f;

    ChatWindow();
    std::function<void(const std::string&)> onSend;
    void focusInput() { input_->focus(); }
    void sync(const ClientWorld& world);  // copies chat lines the world received since the last call

private:
    void submit(gui::TextBox& box);
    void cancel(gui::TextBox& box);

    gui::TextLog* log_ = nullptr;
    gui::TextBox* input_ = nullptr;
    const ClientWorld* world_ = nullptr;
    uint64_t serial_ = 0;
};

// Settings and logout buttons.
class MenuWindow : public gui::Window {
public:
    static constexpr float WIDTH = 240.f;

    MenuWindow();
    std::function<void()> onSettings;
    std::function<void()> onLogout;

private:
    void addButton(const char* text, std::function<void()>& action, float y);
};

// Fixed column on the right edge of the screen, always visible: holds the status and menu windows.
// Its width is in GUI units, so it grows with the HUD scale; the game frame is centred in the rest.
class SidePanel : public gui::Panel {
public:
    static constexpr float WIDTH = 260.f;
    static constexpr float MARGIN = 10.f;

    SidePanel();
    void onLayout(sf::Vector2f parentSize) override;  // full screen height
};

}  // namespace g2d::ui
