#pragma once
#include <boost/asio.hpp>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Network/Connection.h"
#include "Network/NetworkMessage.h"

namespace g2d {

// Runs Boost.Asio on a background thread and hands complete messages to the render thread via a queue.
class NetClient {
public:
    struct Event {
        enum class Type { Connected, Message, Disconnected } type;
        std::vector<uint8_t> data;
        std::string reason;
    };

    NetClient() = default;
    ~NetClient();
    NetClient(const NetClient&) = delete;
    NetClient& operator=(const NetClient&) = delete;

    void connect(const std::string& host, uint16_t port);
    void send(NetworkMessage&& w);
    void disconnect();
    bool poll(Event& out);
    size_t bytesReceived() const { return bytesReceived_; }

private:
    void push(Event e);

    boost::asio::io_context io_;
    std::optional<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> work_;
    std::thread thread_;
    std::shared_ptr<Connection> conn_;
    boost::asio::ip::tcp::resolver resolver_{io_};
    std::mutex mutex_;
    std::deque<Event> events_;
    std::atomic<size_t> bytesReceived_{0};
};

}  // namespace g2d
