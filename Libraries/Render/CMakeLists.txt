# Sprite atlas (SFML textures for the asset sheets) used by Client and MapEditor.
game2d_library(game_render
  SOURCES src/SpriteAtlas.cpp
  PUBLIC game_assets game_sprite SFML::Graphics)
