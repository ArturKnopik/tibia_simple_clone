add_executable(Server src/main.cpp)
target_link_libraries(Server PRIVATE game_server_network game_server_game)
