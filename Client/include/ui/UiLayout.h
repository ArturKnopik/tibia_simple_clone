#pragma once
// Layout constants shared by the HUD windows.
#include "Gui/Window.h"

namespace g2d::ui {

constexpr float BUTTON_HEIGHT = 26.f;
constexpr float BUTTON_SPACING = 4.f;
constexpr float CONTENT_PADDING = 8.f;
constexpr float CONTENT_TOP = gui::Window::TITLE_HEIGHT + 6.f;
constexpr float SCREEN_MARGIN = 10.f; // distance of the HUD windows from the window edges

} // namespace g2d::ui
