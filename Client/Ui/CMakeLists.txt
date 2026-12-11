# The game's windows (login screen, HUD, chat, inventory, settings), one component class per file.
game2d_library(game_client_ui
  SOURCES src/LoginForm.cpp src/LoginScreen.cpp src/InfoBar.cpp src/StatusWindow.cpp src/ChatWindow.cpp
          src/InventoryWindow.cpp src/MenuWindow.cpp src/SidePanel.cpp src/SettingsWindow.cpp src/Hud.cpp
  PUBLIC game_gui game_client_world game_client_settings)
