#include "NetClient.h"

namespace g2d {

namespace asio = boost::asio;
using asio::ip::tcp;

NetClient::~NetClient() {
    disconnect();
}

void NetClient::push(Event e) {
    std::lock_guard lock(mutex_);
    events_.push_back(std::move(e));
}

bool NetClient::poll(Event& out) {
    std::lock_guard lock(mutex_);
    if (events_.empty()) {
        return false;
    }
    out = std::move(events_.front());
    events_.pop_front();
    return true;
}

void NetClient::connect(const std::string& host, uint16_t port) {
    work_.emplace(io_.get_executor());
    thread_ = std::thread([this] { io_.run(); });
    resolver_.async_resolve(host, std::to_string(port), [this](boost::system::error_code ec, tcp::resolver::results_type results) {
        if (ec) {
            return push({Event::Type::Disconnected, {}, "Cannot resolve host: " + ec.message()});
        }
        auto socket = std::make_shared<tcp::socket>(io_);
        asio::async_connect(*socket, results, [this, socket](boost::system::error_code ec2, const tcp::endpoint&) {
            if (ec2) {
                return push({Event::Type::Disconnected, {}, "Cannot connect: " + ec2.message()});
            }
            conn_ = std::make_shared<Connection>(std::move(*socket));
            conn_->start(
                [this](std::vector<uint8_t>&& m) {
                    bytesReceived_ += m.size();
                    push({Event::Type::Message, std::move(m), {}});
                },
                [this](const std::string& reason) { push({Event::Type::Disconnected, {}, reason}); });
            push({Event::Type::Connected, {}, {}});
        });
    });
}

void NetClient::send(NetworkMessage&& w) {
    asio::post(io_, [this, buf = std::move(w.data())]() mutable {
        if (conn_) {
            conn_->send(std::move(buf));
        }
    });
}

void NetClient::disconnect() {
    if (!thread_.joinable()) {
        return;
    }
    asio::post(io_, [this] {
        if (conn_) {
            conn_->close("client disconnect");
        }
        resolver_.cancel();
    });
    work_.reset();
    // give the close a moment to flush, then stop
    auto t = std::make_shared<asio::steady_timer>(io_, std::chrono::milliseconds(100));
    t->async_wait([this, t](auto) { io_.stop(); });
    thread_.join();
    conn_.reset();
}

}  // namespace g2d
