add_executable(Client
  src/main.cpp
  src/GameClient.cpp
  src/GameClientInput.cpp
  src/GameClientRender.cpp
  src/GameClientHud.cpp
)
target_include_directories(Client PRIVATE include)
target_link_libraries(Client PRIVATE
  game_client_ui game_client_world game_client_settings game_client_network game_client_input
  game_render game_gui SFML::Graphics SFML::Window SFML::System)

# Release builds are GUI applications without a console window (logs still go to the log file).
# mainCRTStartup keeps the standard main() entry point, so no WinMain is needed.
if(MSVC)
  target_link_options(Client PRIVATE
    $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>
    $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>)
endif()
