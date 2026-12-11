find_package(ImGui-SFML CONFIG REQUIRED)

add_executable(MapEditor
  src/main.cpp src/EditorApp.cpp src/EditorInput.cpp src/EditorCanvas.cpp src/EditorUi.cpp src/EditorPopups.cpp
  src/EditorSpawns.cpp src/EditorAssetCreator.cpp
  src/AssetCreatorWindow.cpp src/AssetCreatorCanvas.cpp src/AssetCreatorPanels.cpp)
target_include_directories(MapEditor PRIVATE include)
target_link_libraries(MapEditor PRIVATE
  game_editor_document game_editor_spawns game_editor_asset_creator game_editor_file_dialog
  game_render ImGui-SFML::ImGui-SFML)
