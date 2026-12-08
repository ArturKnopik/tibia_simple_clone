#pragma once
#include <functional>
#include <string>
#include <vector>

#include "ClientSettings.h"
#include "Gui/Widgets.h"

namespace g2d::ui {

// Settings editor. Works on its own copy of the settings and reports every change through the callbacks.
// The "Debug" section (fullscreen, zoom, stack view, collision overlay) is shown only in debug mode.
class SettingsWindow : public gui::Window {
public:
    static constexpr float WIDTH = 380.f;

    SettingsWindow();
    std::function<void(const ClientSettings&)> onSettingsChanged;
    std::function<void(const DebugOptions&)> onDebugChanged;

    void refresh(const ClientSettings& settings, const DebugOptions& debug, bool debugMode);
    void open(const ClientSettings& settings, const DebugOptions& debug, bool debugMode);
    void onLayout(sf::Vector2f parentSize) override;

private:
    using Notify = void (SettingsWindow::*)();

    void buildInterfaceSection(gui::Widget& parent);
    void buildGameSection(gui::Widget& parent);
    void buildDebugSection(gui::Widget& parent);
    void buildButtons(gui::Widget& parent);
    void addHeader(gui::Widget& parent, const char* text);
    template <class T>
    void addSlider(gui::Widget& parent, const char* label, float min, float max, float step, T& field,
                   std::function<std::string(float)> format, Notify notify);
    void addCheck(gui::Widget& parent, const char* label, bool& field, Notify notify);
    void settingsChanged();
    void debugChanged();
    void resetDefaults();
    void close();

    ClientSettings settings_;
    DebugOptions debug_;
    gui::Column* column_ = nullptr;
    gui::Column* debugSection_ = nullptr;
    std::vector<std::function<void()>> refreshers_;  // copy the values above into the controls
};

}  // namespace g2d::ui
