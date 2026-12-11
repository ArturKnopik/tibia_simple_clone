# Client components (dependencies point down the list):
#   Settings  client settings file (headless, unit tested)
#   World     client-side game state built from server packets (headless, unit tested)
#   Network   connection to the server
#   Input     key/mouse bindings
#   Ui        HUD and login windows built from the Gui library
#   App       the Client executable (window, rendering, input handling)
add_subdirectory(Settings)
add_subdirectory(World)
add_subdirectory(Network)
add_subdirectory(Input)
add_subdirectory(Ui)
add_subdirectory(App)
