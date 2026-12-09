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
  src/InputBindings.cpp
  src/ui/LoginForm.cpp
  src/ui/LoginScreen.cpp
  src/ui/InfoBar.cpp
  src/ui/StatusWindow.cpp
  src/ui/ChatWindow.cpp
  src/ui/InventoryWindow.cpp
  src/ui/MenuWindow.cpp
  src/ui/SidePanel.cpp
  src/ui/SettingsWindow.cpp
  src/ui/Hud.cpp
)
target_include_directories(Client PRIVATE include)
target_link_libraries(Client PRIVATE game_client_core game_render game_gui SFML::Graphics SFML::Window SFML::System)
game2d_ide_files(game_client_core FOLDER Libraries PATHS include/ClientWorld.h include/ClientSettings.h)
game2d_ide_files(Client FOLDER Apps PATHS include/GameClient.h include/NetClient.h include/ui)
game2d_ide_app(Client)

# Release builds are GUI applications without a console window (logs still go to the log file).
# mainCRTStartup keeps the standard main() entry point, so no WinMain is needed.
if(MSVC)
    target_link_options(Client PRIVATE
        $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>
        $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>)
endif()
