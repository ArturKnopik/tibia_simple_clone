# Client/server packets on top of NetworkMessage.
game2d_library(game_protocol
  SOURCES src/Protocol.cpp
  PUBLIC game_network game_map game_item)
