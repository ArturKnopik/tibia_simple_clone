find_package(Boost CONFIG REQUIRED COMPONENTS system asio)

add_library(game_shared STATIC
  Assets/Assets.cpp
  Core/Paths.cpp
  Core/Scheduler.cpp
  Item/ItemType.cpp
  Item/Item.cpp
  Item/Inventory.cpp
  Item/Equipment.cpp
  Tile/Tile.cpp
  Map/Map.cpp
  Map/Pathfinding.cpp
  Serialization/MapIO.cpp
  Serialization/JsonManifest.cpp
  Protocol/Protocol.cpp
  Network/Connection.cpp
)
target_include_directories(game_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(game_shared PUBLIC nlohmann_json::nlohmann_json Boost::system Boost::asio Threads::Threads)
if(WIN32)
  target_link_libraries(game_shared PUBLIC ws2_32 mswsock)
endif()
game2d_ide_files(game_shared FOLDER Libraries PATHS Assets Core Item Tile Map Serialization Protocol Network)

if(GAME2D_BUILD_CLIENT OR GAME2D_BUILD_EDITOR)
  add_library(game_render STATIC Render/SpriteAtlas.cpp)
  target_link_libraries(game_render PUBLIC game_shared SFML::Graphics)
  game2d_ide_files(game_render FOLDER Libraries PATHS Render)
endif()
