# JSON manifest loading (a list of JSON files merged into one document).
game2d_library(game_serialization
  SOURCES src/JsonManifest.cpp
  PUBLIC nlohmann_json::nlohmann_json)
