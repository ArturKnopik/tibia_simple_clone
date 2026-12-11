game2d_library(game_editor_asset_creator
  SOURCES src/ImageImport.cpp src/SelectionTool.cpp src/AssetKinds.cpp src/AssetCommitter.cpp
  PUBLIC game_assets game_sprite
  PRIVATE game_serialization SFML::Graphics)
