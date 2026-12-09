find_package(sol2 CONFIG REQUIRED)
find_path(LUAJIT_INCLUDE_DIR luajit.h PATH_SUFFIXES luajit REQUIRED)
find_library(LUAJIT_LIBRARY NAMES lua51 luajit-5.1 luajit REQUIRED)

add_library(game_server_lib STATIC
  src/Config.cpp
  src/Accounts.cpp
  src/Game.cpp
  src/Combat.cpp
  src/GameItems.cpp
  src/PlayerSave.cpp
  src/ScriptEngine.cpp
  src/Session.cpp
  src/Server.cpp
)
target_include_directories(game_server_lib PUBLIC include ${LUAJIT_INCLUDE_DIR})
target_compile_definitions(game_server_lib PUBLIC SOL_LUAJIT=1 SOL_ALL_SAFETIES_ON=1)
target_link_libraries(game_server_lib PUBLIC game_shared sol2::sol2 ${LUAJIT_LIBRARY})
if(MSVC)
  target_compile_options(game_server_lib PRIVATE /bigobj)
endif()

add_executable(Server src/main.cpp)
target_link_libraries(Server PRIVATE game_server_lib)
game2d_ide_files(game_server_lib FOLDER Libraries PATHS include)
game2d_ide_files(Server FOLDER Apps)
game2d_ide_app(Server)
