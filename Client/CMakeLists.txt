# ClientWorld and the settings file are reused by the tests (headless)
add_library(game_client_core STATIC src/ClientWorld.cpp src/ClientSettings.cpp)
target_include_directories(game_client_core PUBLIC include)
target_link_libraries(game_client_core PUBLIC game_shared)
game2d_add_headers(game_client_core include/ClientWorld.h include/ClientSettings.h)

add_executable(Client
  src/main.cpp
  src/NetClient.cpp
  src/GameClient.cpp
  src/GameClientInput.cpp
  src/GameClientRender.cpp
  src/GameClientHud.cpp
  src/ui/LoginScreen.cpp
  src/ui/HudWindows.cpp
  src/ui/SettingsWindow.cpp
  src/ui/Hud.cpp
)
target_include_directories(Client PRIVATE include)
game2d_add_headers(Client include/GameClient.h include/NetClient.h include/ui/*.h)
target_link_libraries(Client PRIVATE game_client_core game_render game_gui SFML::Graphics SFML::Window SFML::System)
