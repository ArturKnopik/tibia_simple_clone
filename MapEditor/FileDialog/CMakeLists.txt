game2d_library(game_editor_file_dialog
  SOURCES src/NativeFileDialog.cpp)
if(WIN32)
  target_link_libraries(game_editor_file_dialog PRIVATE comdlg32)
endif()
