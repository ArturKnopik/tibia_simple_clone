# Reusable retained-mode GUI library on top of SFML (no game code): widget tree, event routing, built-in
# widgets, layout helpers and a factory that builds widget trees (incl. custom widget types) from JSON.
add_library(game_gui STATIC
  src/Draw.cpp
  src/Widget.cpp
  src/Gui.cpp
  src/Widgets.cpp
  src/TextBox.cpp
  src/TextLog.cpp
  src/Controls.cpp
  src/Layout.cpp
  src/WidgetFactory.cpp
)
target_include_directories(game_gui PUBLIC include)
target_link_libraries(game_gui PUBLIC SFML::Graphics SFML::Window nlohmann_json::nlohmann_json)
game2d_add_headers(game_gui include/*.h)
