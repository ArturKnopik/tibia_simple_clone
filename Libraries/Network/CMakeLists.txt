# TCP connection with message framing and the binary NetworkMessage.
game2d_library(game_network
  SOURCES src/Connection.cpp
  PUBLIC game_core Boost::system Boost::asio Threads::Threads)
if(WIN32)
  target_link_libraries(game_network PUBLIC ws2_32 mswsock)
endif()
