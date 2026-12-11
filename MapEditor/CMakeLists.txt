# Map editor components (dependencies point down the list):
#   Document      UI-independent map document: undo/redo, clipboard, validation (unit tested)
#   Spawns        monster spawn file (Lua) reading and writing (unit tested)
#   AssetCreator  image import, selection geometry, asset kinds, saving the staging list (unit tested)
#   FileDialog    native open-file dialog
#   App           the MapEditor executable (ImGui windows, canvas, input)
add_subdirectory(Document)
add_subdirectory(Spawns)
add_subdirectory(AssetCreator)
add_subdirectory(FileDialog)
add_subdirectory(App)
