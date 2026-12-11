#pragma once
#include "Accounts.h"
#include "Creature.h"
#include "Network/Connection.h"
#include "Protocol/Protocol.h"

#include <boost/asio.hpp>
#include <chrono>
#include <memory>
#include <string>

namespace g2d {

class Game;

// One client connection: login handshake, then forwards validated requests to Game.
class Session final : public ClientSink, public std::enable_shared_from_this<Session>
{
public:
	Session(std::shared_ptr<Connection> connection, Game& game, const AccountStore& accounts,
	        boost::asio::thread_pool& workers);
	~Session() override;

	void start();
	void sendRaw(std::vector<uint8_t> message) override;
	void kick(const std::string& reason) override;
	const std::shared_ptr<Connection>& connection() const { return m_connection; }

private:
	enum class State
	{
		AwaitLogin,
		Authenticating,
		Authenticated,
		InGame,
		Closed
	};

	void onMessage(std::vector<uint8_t>&& messageBytes);
	void onClose(const std::string& reason);
	void handleLobbyMessage(ClientOp operation, NetworkMessage& incomingMessage);
	void handleGameMessage(ClientOp operation, NetworkMessage& incomingMessage);
	void handleLogin(NetworkMessage& incomingMessage);
	void loginResult(std::optional<Account> account);
	void handleEnterWorld();
	bool rateLimited();

	std::shared_ptr<Connection> m_connection;
	Game& m_game;
	const AccountStore& m_accounts;
	boost::asio::thread_pool& m_workers;
	State m_state = State::AwaitLogin;
	Account m_account;
	bool m_claimed = false;
	uint32_t m_playerId = 0;
	int m_loginFailures = 0;
	std::chrono::steady_clock::time_point m_windowStart{};
	int m_windowCount = 0;
};

} // namespace g2d
