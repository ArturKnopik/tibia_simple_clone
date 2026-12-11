# Position, Thing, logging, data paths, task dispatcher.
game2d_library(game_core
  SOURCES src/Paths.cpp src/TaskDispatcher.cpp
  PUBLIC Threads::Threads)
