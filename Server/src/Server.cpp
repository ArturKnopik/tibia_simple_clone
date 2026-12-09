#include "Server.h"

#include "Core/Log.h"
#include "Game.h"
#include "Network/Connection.h"
#include "Session.h"

namespace g2d {

namespace asio = boost::asio;
using asio::ip::tcp;

Server::Server(asio::io_context& io, Game& game, const AccountStore& accounts, const ServerConfig& config) :
    m_ioContext(io), m_game(game), m_accounts(accounts), m_config(config), m_acceptor(io)
{}

Server::~Server()
{
	stop();
	m_workers.join();
}

bool Server::listen(std::string& error)
{
	boost::system::error_code ec;
	auto addr = asio::ip::make_address(m_config.bindAddress, ec);
	if (ec) {
		error = "invalid bind address " + m_config.bindAddress;
		return false;
	}
	tcp::endpoint ep(addr, m_config.port);
	m_acceptor.open(ep.protocol(), ec);
	if (!ec) {
		m_acceptor.set_option(tcp::acceptor::reuse_address(true), ec);
	}
	if (!ec) {
		m_acceptor.bind(ep, ec);
	}
	if (!ec) {
		m_acceptor.listen(asio::socket_base::max_listen_connections, ec);
	}
	if (ec) {
		error = "listen on " + m_config.bindAddress + ":" + std::to_string(m_config.port) + " failed: " + ec.message();
		return false;
	}
	m_port = m_acceptor.local_endpoint().port();
	if (!addr.is_loopback() && !m_config.allowInsecureRemote) {
		log::warn(
		    "Listening on {} without TLS: non-loopback clients will be refused (set allowInsecureRemote only for trusted LANs)",
		    m_config.bindAddress);
	}
	log::info("Server listening on {}:{}", m_config.bindAddress, m_port);
	accept();
	return true;
}

void Server::accept()
{
	m_acceptor.async_accept([this](boost::system::error_code ec, tcp::socket socket) {
		if (ec) {
			if (ec != asio::error::operation_aborted) {
				log::warn("accept failed: {}", ec.message());
			}
			if (m_acceptor.is_open()) {
				accept();
			}
			return;
		}
		auto conn = std::make_shared<Connection>(std::move(socket));
		if (!conn->isLoopback() && !m_config.allowInsecureRemote) {
			log::warn("Refused plaintext connection from {} (TLS not configured)", conn->remoteAddress());
			boost::system::error_code ignored;
		} else {
			conn->setIdleTimeout(std::chrono::seconds(m_config.idleTimeoutSec));
			log::info("Connection from {}", conn->remoteAddress());
			auto session = std::make_shared<Session>(conn, m_game, m_accounts, m_workers);
			std::erase_if(m_sessions, [](auto& w) { return w.expired(); });
			m_sessions.push_back(session);
			session->start();
		}
		accept();
	});
}

void Server::stop()
{
	boost::system::error_code ec;
	m_acceptor.close(ec);
	for (auto& w : m_sessions) {
		if (auto s = w.lock()) {
			s->connection()->close("server stopping");
		}
	}
	m_sessions.clear();
}

} // namespace g2d
