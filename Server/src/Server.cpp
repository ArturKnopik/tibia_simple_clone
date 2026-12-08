#include "Server.h"

#include "Core/Log.h"
#include "Game.h"
#include "Network/Connection.h"
#include "Session.h"

namespace g2d {

namespace asio = boost::asio;
using asio::ip::tcp;

Server::Server(asio::io_context& io, Game& game, const AccountStore& accounts, const ServerConfig& config)
    : io_(io), game_(game), accounts_(accounts), config_(config), acceptor_(io) {}

Server::~Server() {
    stop();
    workers_.join();
}

bool Server::listen(std::string& error) {
    boost::system::error_code ec;
    auto addr = asio::ip::make_address(config_.bindAddress, ec);
    if (ec) {
        error = "invalid bind address " + config_.bindAddress;
        return false;
    }
    tcp::endpoint ep(addr, config_.port);
    acceptor_.open(ep.protocol(), ec);
    if (!ec) {
        acceptor_.set_option(tcp::acceptor::reuse_address(true), ec);
    }
    if (!ec) {
        acceptor_.bind(ep, ec);
    }
    if (!ec) {
        acceptor_.listen(asio::socket_base::max_listen_connections, ec);
    }
    if (ec) {
        error = "listen on " + config_.bindAddress + ":" + std::to_string(config_.port) + " failed: " + ec.message();
        return false;
    }
    port_ = acceptor_.local_endpoint().port();
    if (!addr.is_loopback() && !config_.allowInsecureRemote) {
        log::warn("Listening on {} without TLS: non-loopback clients will be refused (set allowInsecureRemote only for trusted LANs)",
                  config_.bindAddress);
    }
    log::info("Server listening on {}:{}", config_.bindAddress, port_);
    accept();
    return true;
}

void Server::accept() {
    acceptor_.async_accept([this](boost::system::error_code ec, tcp::socket socket) {
        if (ec) {
            if (ec != asio::error::operation_aborted) {
                log::warn("accept failed: {}", ec.message());
            }
            if (acceptor_.is_open()) {
                accept();
            }
            return;
        }
        auto conn = std::make_shared<Connection>(std::move(socket));
        if (!conn->isLoopback() && !config_.allowInsecureRemote) {
            log::warn("Refused plaintext connection from {} (TLS not configured)", conn->remoteAddress());
            boost::system::error_code ignored;
        } else {
            conn->setIdleTimeout(std::chrono::seconds(config_.idleTimeoutSec));
            log::info("Connection from {}", conn->remoteAddress());
            auto session = std::make_shared<Session>(conn, game_, accounts_, workers_);
            std::erase_if(sessions_, [](auto& w) { return w.expired(); });
            sessions_.push_back(session);
            session->start();
        }
        accept();
    });
}

void Server::stop() {
    boost::system::error_code ec;
    acceptor_.close(ec);
    for (auto& w : sessions_) {
        if (auto s = w.lock()) {
            s->connection()->close("server stopping");
        }
    }
    sessions_.clear();
}

}  // namespace g2d
