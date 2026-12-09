#pragma once
#include "Accounts.h"
#include "Config.h"

#include <boost/asio.hpp>
#include <memory>
#include <string>
#include <vector>

namespace g2d {

class Game;
class Session;

// Asynchronous TCP acceptor. Network I/O and game logic share one io_context thread,
// which keeps game state single-threaded and deterministic; password hashing runs on a worker pool.
class Server
{
public:
	Server(boost::asio::io_context& io, Game& game, const AccountStore& accounts, const ServerConfig& config);
	~Server();

	bool listen(std::string& error);
	uint16_t port() const { return m_port; }
	void stop();

private:
	void accept();

	boost::asio::io_context& m_ioContext;
	Game& m_game;
	const AccountStore& m_accounts;
	const ServerConfig& m_config;
	boost::asio::ip::tcp::acceptor m_acceptor;
	boost::asio::thread_pool m_workers{2};
	std::vector<std::weak_ptr<Session>> m_sessions;
	uint16_t m_port = 0;
};

} // namespace g2d
