# ClientWorld and the settings file are reused by the tests (headless)
add_library(game_client_core STATIC src/ClientWorld.cpp src/ClientSettings.cpp)
target_include_directories(game_client_core PUBLIC include)
target_link_libraries(game_client_core PUBLIC game_shared)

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
target_link_libraries(Client PRIVATE game_client_core game_render game_gui SFML::Graphics SFML::Window SFML::System)
