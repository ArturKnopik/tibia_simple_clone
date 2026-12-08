find_package(Boost CONFIG REQUIRED COMPONENTS system asio)

add_library(game_shared STATIC
  Core/Paths.cpp
  Item/ItemType.cpp
  Item/Item.cpp
  Tile/Tile.cpp
  Map/Map.cpp
  Map/Pathfinding.cpp
  Serialization/MapIO.cpp
  Protocol/Protocol.cpp
  Network/Connection.cpp
)
target_include_directories(game_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(game_shared PUBLIC nlohmann_json::nlohmann_json Boost::system Boost::asio Threads::Threads)
if(WIN32)
  target_link_libraries(game_shared PUBLIC ws2_32 mswsock)
endif()

if(GAME2D_BUILD_CLIENT OR GAME2D_BUILD_EDITOR)
  add_library(game_render STATIC Render/SpriteAtlas.cpp)
  target_link_libraries(game_render PUBLIC game_shared SFML::Graphics)
endif()
