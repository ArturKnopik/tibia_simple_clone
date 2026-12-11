# Asset manifest (Data/assets.json): item types, outfits, animation groups and pluggable asset sections.
game2d_library(game_assets
  SOURCES src/Assets.cpp
  PUBLIC game_item game_sprite nlohmann_json::nlohmann_json
  PRIVATE game_serialization)
