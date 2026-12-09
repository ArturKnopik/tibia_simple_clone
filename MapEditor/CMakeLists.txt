find_package(ImGui-SFML CONFIG REQUIRED)

# UI-independent document model (undo/redo, clipboard, validation) - unit tested
add_library(map_editor_core STATIC src/EditorDocument.cpp)
target_include_directories(map_editor_core PUBLIC include)
target_link_libraries(map_editor_core PUBLIC game_shared)

add_executable(MapEditor src/main.cpp src/EditorApp.cpp src/EditorInput.cpp src/EditorCanvas.cpp src/EditorUi.cpp src/EditorPopups.cpp)
target_include_directories(MapEditor PRIVATE include)
target_link_libraries(MapEditor PRIVATE map_editor_core game_render ImGui-SFML::ImGui-SFML)
game2d_ide_files(map_editor_core FOLDER Libraries PATHS include/EditorDocument.h)
game2d_ide_files(MapEditor FOLDER Apps PATHS include/EditorApp.h)
game2d_ide_app(MapEditor)
