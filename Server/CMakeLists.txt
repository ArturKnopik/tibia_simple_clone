# Server components (dependencies point down the list):
#   Configuration  server settings read from config/config.lua
#   Accounts       account file, password hashing
#   ItemDecay      timed item transformations on the task dispatcher
#   Game           world state, creatures, combat, items, player saves, Lua scripting
#   Network        TCP listener and per-client sessions
#   App            the Server executable
include(Game2DLua)

add_subdirectory(Configuration)
add_subdirectory(Accounts)
add_subdirectory(ItemDecay)
add_subdirectory(Game)
add_subdirectory(Network)
add_subdirectory(App)
