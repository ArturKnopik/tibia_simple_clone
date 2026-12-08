#include "ui/HudWindows.h"

#include <algorithm>
#include <format>

#include "Gui/Gui.h"

namespace g2d::ui {

namespace {

constexpr size_t MAX_CHAT = 200;
constexpr float BUTTON_H = 26.f;
constexpr float CONTENT_TOP = gui::Window::TITLE_HEIGHT + 6.f;

sf::Color chatColor(uint8_t type) {
    switch (type) {
        case 1:  // event
            return {255, 255, 255};
        case 2:  // warning
            return {255, 120, 100};
        case 3:  // look
            return {150, 220, 150};
        case 10:  // speech
            return {255, 240, 120};
        default:
            return {200, 200, 200};
    }
}

}  // namespace

// ------------------------------------------------------------------ InfoBar

InfoBar::InfoBar() {
    setMouseTransparent(true);
    setSize({900.f, 44.f});
    setAnchor(gui::Anchor::TopLeft, {8.f, 4.f});
    info_ = &add<gui::Label>();
    info_->setSize({900.f, 20.f});
    help_ = &add<gui::Label>();
    help_->setPosition({0.f, 20.f});
    help_->setSize({900.f, 18.f});
    help_->setTextSize(12);
    help_->setColor(sf::Color(160, 160, 160));
}

// ------------------------------------------------------------------ StatusWindow

StatusWindow::StatusWindow() : gui::Window("Status") {
    setSize({WIDTH, 100.f});
    setDraggable(false);  // docked in the side panel
    setAnchor(gui::Anchor::TopRight, {-SidePanel::MARGIN, SidePanel::MARGIN});
    health_ = &addBar(sf::Color(190, 30, 30), CONTENT_TOP + 2.f, 18.f);
    experience_ = &addBar(sf::Color(60, 130, 240), CONTENT_TOP + 26.f, 10.f);
    level_ = &add<gui::Label>("", gui::Align::Center);
    level_->setPosition({10.f, CONTENT_TOP + 42.f});
    level_->setSize({WIDTH - 20.f, 24.f});
}

gui::ProgressBar& StatusWindow::addBar(sf::Color color, float y, float height) {
    auto& bar = add<gui::ProgressBar>(color);
    bar.setPosition({10.f, y});
    bar.setSize({WIDTH - 20.f, height});
    return bar;
}

void StatusWindow::update(const PlayerStats& st) {
    if (st.maxHealth == 0) {
        return;
    }
    health_->setValue(float(st.health) / float(st.maxHealth));
    health_->setText(std::format("HP {} / {}", st.health, st.maxHealth));
    const uint64_t span = st.nextLevel > st.levelStart ? st.nextLevel - st.levelStart : 1;
    experience_->setValue(float(st.experience - std::min(st.experience, st.levelStart)) / float(span));
    level_->setText(std::format("Level {}   Exp {} / {}", st.level, st.experience, st.nextLevel));
}

// ------------------------------------------------------------------ ChatWindow

ChatWindow::ChatWindow() : gui::Window("Chat") {
    setSize({WIDTH, HEIGHT});
    setAnchor(gui::Anchor::BottomLeft, {10.f, -10.f});
    log_ = &add<gui::TextLog>();
    log_->setPosition({8.f, CONTENT_TOP});
    log_->setSize({WIDTH - 16.f, HEIGHT - CONTENT_TOP - 40.f});
    input_ = &add<gui::TextBox>();
    input_->setPosition({8.f, HEIGHT - 34.f});
    input_->setSize({WIDTH - 16.f, 26.f});
    input_->setMaxLength(MAX_CHAT);
    input_->setPlaceholder("Press Enter to chat");
    input_->onSubmit = [this](gui::TextBox& box) { submit(box); };
    input_->onEscape = [this](gui::TextBox& box) { cancel(box); };
}

void ChatWindow::submit(gui::TextBox& box) {
    const std::string text = box.text();
    cancel(box);
    if (!text.empty() && onSend) {
        onSend(text);
    }
}

void ChatWindow::cancel(gui::TextBox& box) {
    box.clear();
    if (gui()) {
        gui()->setFocus(nullptr);
    }
}

void ChatWindow::sync(const ClientWorld& world) {
    if (world_ != &world) {  // a new login creates a new world with its own line counter
        world_ = &world;
        serial_ = 0;
    }
    const auto& chat = world.chat;
    const size_t fresh = size_t(std::min<uint64_t>(world.chatSerial - serial_, chat.size()));
    for (size_t i = chat.size() - fresh; i < chat.size(); ++i) {
        log_->addLine(chat[i].text, chatColor(chat[i].type));
    }
    serial_ = world.chatSerial;
}

// ------------------------------------------------------------------ MenuWindow

MenuWindow::MenuWindow() : gui::Window("Menu") {
    setSize({WIDTH, CONTENT_TOP + 2.f * (BUTTON_H + 4.f) + 4.f});
    setDraggable(false);  // docked in the side panel
    setAnchor(gui::Anchor::BottomRight, {-SidePanel::MARGIN, -SidePanel::MARGIN});
    addButton("Settings (F10)", onSettings, CONTENT_TOP);
    addButton("Logout", onLogout, CONTENT_TOP + BUTTON_H + 4.f);
}

// The button calls whatever `action` holds when clicked, so callbacks can be assigned after construction.
void MenuWindow::addButton(const char* text, std::function<void()>& action, float y) {
    auto& button = add<gui::Button>(text, [&action] {
        if (action) {
            action();
        }
    });
    button.setPosition({8.f, y});
    button.setSize({WIDTH - 16.f, BUTTON_H});
}

// ------------------------------------------------------------------ SidePanel

SidePanel::SidePanel() : gui::Panel(gui::PanelStyle::Raised) {
    setSize({WIDTH, 0.f});
    setAnchor(gui::Anchor::TopRight);
}

void SidePanel::onLayout(sf::Vector2f parentSize) {
    setSize({WIDTH, parentSize.y});
}

}  // namespace g2d::ui
