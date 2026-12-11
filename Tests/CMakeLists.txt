find_package(GTest CONFIG REQUIRED)

add_executable(Tests
  test_tile.cpp
  test_protocol.cpp
  test_accounts.cpp
  test_integration.cpp
  crash_handler.cpp
  test_editor.cpp
  test_client_settings.cpp
  test_dispatcher.cpp
  test_inventory.cpp
  test_json_manifest.cpp
  test_assets.cpp
  test_asset_creator.cpp
  test_item_decay.cpp
  test_stress.cpp
)
if(TARGET game_gui)
  target_sources(Tests PRIVATE test_gui.cpp)
  target_link_libraries(Tests PRIVATE game_gui)
endif()
target_link_libraries(Tests PRIVATE
  game_core game_serialization game_sprite game_item game_map game_assets game_network game_protocol
  game_server_network game_server_game game_server_accounts game_server_item_decay
  game_client_world game_client_settings
  game_editor_document game_editor_spawns game_editor_asset_creator game2d_lua
  GTest::gtest GTest::gtest_main)
if(MSVC)
  target_compile_options(Tests PRIVATE /bigobj)
endif()
include(GoogleTest)
gtest_discover_tests(Tests DISCOVERY_MODE PRE_TEST)
