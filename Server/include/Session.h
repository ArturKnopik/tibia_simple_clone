#pragma once
#include <boost/asio.hpp>
#include <chrono>
#include <memory>
#include <string>

#include "Accounts.h"
#include "Creature.h"
#include "Network/Connection.h"
#include "Protocol/Protocol.h"

namespace g2d {

class Game;

// One client connection: login handshake, then forwards validated requests to Game.
class Session final : public ClientSink, public std::enable_shared_from_this<Session> {
public:
    Session(std::shared_ptr<Connection> conn, Game& game, const AccountStore& accounts, boost::asio::thread_pool& workers);
    ~Session() override;

    void start();
    void sendRaw(std::vector<uint8_t> message) override;
    void kick(const std::string& reason) override;
    const std::shared_ptr<Connection>& connection() const { return conn_; }

private:
    enum class State { AwaitLogin, Authenticating, Authenticated, InGame, Closed };

    void onMessage(std::vector<uint8_t>&& msg);
    void onClose(const std::string& reason);
    void handleLobbyMessage(ClientOp op, NetworkMessage& r);
    void handleGameMessage(ClientOp op, NetworkMessage& r);
    void handleLogin(NetworkMessage& r);
    void loginResult(std::optional<Account> account);
    void handleEnterWorld();
    bool rateLimited();

    std::shared_ptr<Connection> conn_;
    Game& game_;
    const AccountStore& accounts_;
    boost::asio::thread_pool& workers_;
    State state_ = State::AwaitLogin;
    Account account_;
    bool claimed_ = false;
    uint32_t playerId_ = 0;
    int loginFailures_ = 0;
    std::chrono::steady_clock::time_point windowStart_{};
    int windowCount_ = 0;
};

}  // namespace g2d
