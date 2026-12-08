#include "ui/SettingsWindow.h"

#include <format>

namespace g2d::ui {

namespace {

constexpr float PAD = 10.f;
constexpr float ROW_H = 22.f;
constexpr float BUTTON_W = 110.f;
const sf::Color HEADER_COLOR(232, 198, 110);

std::string scaleText(float v) {
    return std::format("x{:.2f}", v);
}

std::string intText(float v) {
    return std::to_string(int(v));
}

std::string percentText(float v) {
    return std::format("{}%", int(v));
}

std::string zoomText(float v) {
    return v <= 0.f ? std::string("auto") : std::format("x{:.2f}", v);
}

}  // namespace

SettingsWindow::SettingsWindow() : gui::Window("Settings", true) {
    setSize({WIDTH, 300.f});
    setAnchor(gui::Anchor::Center);
    setVisible(false);
    column_ = &add<gui::Column>(4.f);
    column_->setPosition({PAD, TITLE_HEIGHT + 8.f});
    buildInterfaceSection(*column_);
    buildGameSection(*column_);
    buildDebugSection(*column_);
    buildButtons(*column_);
}

// ------------------------------------------------------------------ building

void SettingsWindow::addHeader(gui::Widget& parent, const char* text) {
    auto& label = parent.add<gui::Label>(text);
    label.setSize({0.f, ROW_H});
    label.setColor(HEADER_COLOR);
}

template <class T>
void SettingsWindow::addSlider(gui::Widget& parent, const char* label, float min, float max, float step, T& field,
                               std::function<std::string(float)> format, Notify notify) {
    auto& row = parent.add<gui::LabeledSlider>(label, min, max, step, float(field));
    gui::Slider& slider = row.slider();
    slider.format = std::move(format);
    slider.onChange = [this, &field, notify](float v) {
        field = T(v);
        (this->*notify)();
    };
    refreshers_.push_back([&slider, &field] { slider.setValue(float(field)); });
}

void SettingsWindow::addCheck(gui::Widget& parent, const char* label, bool& field, Notify notify) {
    auto& box = parent.add<gui::CheckBox>(label, field);
    box.setSize({0.f, ROW_H});
    box.onChange = [this, &field, notify](bool checked) {
        field = checked;
        (this->*notify)();
    };
    refreshers_.push_back([&box, &field] { box.setChecked(field); });
}

void SettingsWindow::buildInterfaceSection(gui::Widget& parent) {
    using S = ClientSettings;
    addHeader(parent, "Interface");
    addSlider(parent, "HUD scale", S::MIN_HUD_SCALE, S::MAX_HUD_SCALE, 0.05f, settings_.hudScale, scaleText,
              &SettingsWindow::settingsChanged);
    addSlider(parent, "Font size", float(S::MIN_FONT_SIZE), float(S::MAX_FONT_SIZE), 1.f, settings_.fontSize, intText,
              &SettingsWindow::settingsChanged);
    addSlider(parent, "Window opacity", float(S::MIN_OPACITY), float(S::MAX_OPACITY), 5.f, settings_.windowOpacity, percentText,
              &SettingsWindow::settingsChanged);
    addCheck(parent, "Show FPS", settings_.showFps, &SettingsWindow::settingsChanged);
}

void SettingsWindow::buildGameSection(gui::Widget& parent) {
    using S = ClientSettings;
    addHeader(parent, "Game");
    addCheck(parent, "Show names", settings_.showNames, &SettingsWindow::settingsChanged);
    addCheck(parent, "Show health bars", settings_.showHealthBars, &SettingsWindow::settingsChanged);
    addCheck(parent, "Vertical sync", settings_.vsync, &SettingsWindow::settingsChanged);
    addSlider(parent, "FPS limit", float(S::MIN_FPS), float(S::MAX_FPS), 10.f, settings_.fpsLimit, intText,
              &SettingsWindow::settingsChanged);
}

void SettingsWindow::buildDebugSection(gui::Widget& parent) {
    debugSection_ = &parent.add<gui::Column>(4.f);
    addHeader(*debugSection_, "Debug");
    addCheck(*debugSection_, "Fullscreen (F11)", settings_.fullscreen, &SettingsWindow::settingsChanged);
    addSlider(*debugSection_, "Zoom (wheel, +/-)", 0.f, 4.f, 0.25f, debug_.zoom, zoomText, &SettingsWindow::debugChanged);
    addCheck(*debugSection_, "Tile stack (F2)", debug_.stackView, &SettingsWindow::debugChanged);
    addCheck(*debugSection_, "Collision overlay (F3)", debug_.collision, &SettingsWindow::debugChanged);
}

void SettingsWindow::buildButtons(gui::Widget& parent) {
    auto& row = parent.add<gui::Widget>();
    row.setMouseTransparent(true);
    row.setSize({0.f, 34.f});
    auto& defaults = row.add<gui::Button>("Defaults", [this] { resetDefaults(); });
    defaults.setPosition({0.f, 6.f});
    defaults.setSize({BUTTON_W, 26.f});
    auto& close = row.add<gui::Button>("Close", [this] { this->close(); });
    close.setPosition({WIDTH - 2.f * PAD - BUTTON_W, 6.f});
    close.setSize({BUTTON_W, 26.f});
}

// ------------------------------------------------------------------ state

void SettingsWindow::refresh(const ClientSettings& settings, const DebugOptions& debug, bool debugMode) {
    settings_ = settings;
    debug_ = debug;
    debugSection_->setVisible(debugMode);
    for (auto& refresh : refreshers_) {
        refresh();
    }
}

void SettingsWindow::open(const ClientSettings& settings, const DebugOptions& debug, bool debugMode) {
    refresh(settings, debug, debugMode);
    setVisible(true);
    bringToFront();
}

void SettingsWindow::settingsChanged() {
    settings_.clamp();
    if (onSettingsChanged) {
        onSettingsChanged(settings_);
    }
}

void SettingsWindow::debugChanged() {
    if (onDebugChanged) {
        onDebugChanged(debug_);
    }
}

// Interface/game defaults; debug mode itself stays as it is.
void SettingsWindow::resetDefaults() {
    ClientSettings defaults;
    defaults.debug = settings_.debug;
    defaults.fullscreen = settings_.fullscreen;
    settings_ = defaults;
    for (auto& refresh : refreshers_) {
        refresh();
    }
    settingsChanged();
}

void SettingsWindow::close() {
    setVisible(false);
    if (onClose) {
        onClose();
    }
}

void SettingsWindow::onLayout(sf::Vector2f parentSize) {
    column_->setSize({WIDTH - 2.f * PAD, column_->preferredHeight()});
    setSize({WIDTH, TITLE_HEIGHT + 8.f + column_->size().y + PAD});
    gui::Window::onLayout(parentSize);
}

}  // namespace g2d::ui
