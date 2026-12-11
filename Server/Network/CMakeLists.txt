game2d_library(game_server_network
  SOURCES src/Server.cpp src/Session.cpp
  PUBLIC game_network game_protocol game_server_accounts game_server_config game_server_game)
