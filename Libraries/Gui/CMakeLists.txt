# Reusable retained-mode GUI library on top of SFML (no game code): widget tree, event routing, built-in
# widgets, layout helpers and a factory that builds widget trees (incl. custom widget types) from JSON.
game2d_library(game_gui
  SOURCES
    src/Draw.cpp
    src/Widget.cpp
    src/Gui.cpp
    src/WidgetFactory.cpp
    src/Label.cpp
    src/Panel.cpp
    src/Button.cpp
    src/TextBox.cpp
    src/CheckBox.cpp
    src/Slider.cpp
    src/Column.cpp
    src/LabeledSlider.cpp
    src/ProgressBar.cpp
    src/TextLog.cpp
    src/Window.cpp
    src/ItemSlot.cpp
    src/ItemGrid.cpp
  PUBLIC SFML::Graphics SFML::Window nlohmann_json::nlohmann_json)
