#pragma once
#include <boost/asio.hpp>
#include <memory>
#include <string>
#include <vector>

#include "Accounts.h"
#include "Config.h"

namespace g2d {

class Game;
class Session;

// Asynchronous TCP acceptor. Network I/O and game logic share one io_context thread,
// which keeps game state single-threaded and deterministic; password hashing runs on a worker pool.
class Server {
public:
    Server(boost::asio::io_context& io, Game& game, const AccountStore& accounts, const ServerConfig& config);
    ~Server();

    bool listen(std::string& error);
    uint16_t port() const { return port_; }
    void stop();

private:
    void accept();

    boost::asio::io_context& io_;
    Game& game_;
    const AccountStore& accounts_;
    const ServerConfig& config_;
    boost::asio::ip::tcp::acceptor acceptor_;
    boost::asio::thread_pool workers_{2};
    std::vector<std::weak_ptr<Session>> sessions_;
    uint16_t port_ = 0;
};

}  // namespace g2d
