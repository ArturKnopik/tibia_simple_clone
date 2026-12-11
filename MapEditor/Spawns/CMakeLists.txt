# The spawns file is read by running it in a small Lua state.
include(Game2DLua)
game2d_library(game_editor_spawns
  SOURCES src/SpawnFile.cpp
  PUBLIC game_core
  PRIVATE game2d_lua)
