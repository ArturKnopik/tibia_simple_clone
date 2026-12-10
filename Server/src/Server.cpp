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
	boost::system::error_code errorCode;
	auto address = asio::ip::make_address(m_config.bindAddress, errorCode);
	if (errorCode) {
		error = "invalid bind address " + m_config.bindAddress;
		return false;
	}
	tcp::endpoint endpoint(address, m_config.port);
	m_acceptor.open(endpoint.protocol(), errorCode);
	if (!errorCode) {
		m_acceptor.set_option(tcp::acceptor::reuse_address(true), errorCode);
	}
	if (!errorCode) {
		m_acceptor.bind(endpoint, errorCode);
	}
	if (!errorCode) {
		m_acceptor.listen(asio::socket_base::max_listen_connections, errorCode);
	}
	if (errorCode) {
		error = "listen on " + m_config.bindAddress + ":" + std::to_string(m_config.port) +
		        " failed: " + errorCode.message();
		return false;
	}
	m_port = m_acceptor.local_endpoint().port();
	if (!address.is_loopback() && !m_config.allowInsecureRemote) {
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
	m_acceptor.async_accept([this](boost::system::error_code errorCode, tcp::socket socket) {
		if (errorCode) {
			if (errorCode != asio::error::operation_aborted) {
				log::warn("accept failed: {}", errorCode.message());
			}
			if (m_acceptor.is_open()) {
				accept();
			}
			return;
		}
		auto connection = std::make_shared<Connection>(std::move(socket));
		if (!connection->isLoopback() && !m_config.allowInsecureRemote) {
			log::warn("Refused plaintext connection from {} (TLS not configured)", connection->remoteAddress());
			boost::system::error_code ignored;
		} else {
			connection->setIdleTimeout(std::chrono::seconds(m_config.idleTimeoutSeconds));
			log::info("Connection from {}", connection->remoteAddress());
			auto session = std::make_shared<Session>(connection, m_game, m_accounts, m_workers);
			std::erase_if(m_sessions, [](auto& session) { return session.expired(); });
			m_sessions.push_back(session);
			session->start();
		}
		accept();
	});
}

void Server::stop()
{
	boost::system::error_code errorCode;
	m_acceptor.close(errorCode);
	for (auto& weakSession : m_sessions) {
		if (auto session = weakSession.lock()) {
			session->connection()->close("server stopping");
		}
	}
	m_sessions.clear();
}

} // namespace g2d
