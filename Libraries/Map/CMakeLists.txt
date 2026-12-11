# Tiles, the map, pathfinding, viewport and the map file format.
game2d_library(game_map
  SOURCES src/Tile.cpp src/Map.cpp src/Pathfinding.cpp src/MapIO.cpp
  PUBLIC game_core game_item nlohmann_json::nlohmann_json)
