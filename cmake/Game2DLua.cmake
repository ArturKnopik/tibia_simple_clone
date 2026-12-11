# LuaJIT + sol2 as one imported target, game2d_lua, shared by every component that runs Lua
# (server configuration, server scripting, the map editor's spawn file reader).
if(TARGET game2d_lua)
  return()
endif()

find_package(sol2 CONFIG REQUIRED)
find_path(LUAJIT_INCLUDE_DIR luajit.h PATH_SUFFIXES luajit REQUIRED)
find_library(LUAJIT_LIBRARY NAMES lua51 luajit-5.1 luajit REQUIRED)

add_library(game2d_lua INTERFACE)
target_include_directories(game2d_lua INTERFACE ${LUAJIT_INCLUDE_DIR})
target_compile_definitions(game2d_lua INTERFACE SOL_LUAJIT=1 SOL_ALL_SAFETIES_ON=1)
target_link_libraries(game2d_lua INTERFACE sol2::sol2 ${LUAJIT_LIBRARY})
