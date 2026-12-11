# Game and ScriptEngine call each other (scripts drive the game, the game raises script events), so they
# form one library.
game2d_library(game_server_game
  SOURCES src/Game.cpp src/Combat.cpp src/GameItems.cpp src/PlayerSave.cpp src/ScriptEngine.cpp
  PUBLIC game_core game_item game_map game_assets game_protocol
         game_server_config game_server_accounts game_server_item_decay
  PRIVATE game2d_lua)
if(MSVC)
  target_compile_options(game_server_game PRIVATE /bigobj)
endif()
