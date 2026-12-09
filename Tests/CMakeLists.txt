find_package(GTest CONFIG REQUIRED)

add_executable(Tests
  test_tile.cpp
  test_protocol.cpp
  test_accounts.cpp
  test_integration.cpp
  crash_handler.cpp
  test_editor.cpp
  test_client_settings.cpp
  test_scheduler.cpp
  test_inventory.cpp
  test_json_manifest.cpp
)
if(TARGET game_gui)
  target_sources(Tests PRIVATE test_gui.cpp)
  target_link_libraries(Tests PRIVATE game_gui)
endif()
target_link_libraries(Tests PRIVATE game_server_lib game_client_core map_editor_core GTest::gtest GTest::gtest_main)
if(MSVC)
  target_compile_options(Tests PRIVATE /bigobj)
endif()
include(GoogleTest)
gtest_discover_tests(Tests DISCOVERY_MODE PRE_TEST)
game2d_ide_files(Tests FOLDER Tests)
game2d_ide_app(Tests)
