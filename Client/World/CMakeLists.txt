game2d_library(game_client_world
  SOURCES src/ClientWorld.cpp
  PUBLIC game_assets game_item game_map game_protocol
  PRIVATE game_sprite)
