#pragma once
#include <boost/asio.hpp>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace g2d {

// Framing (TFS-like header extended with fragmentation):
//   [u16 payloadLen][u8 flags][u32 adler32(payload)][payload]
// flags bit0 = more fragments follow. Logical NetworkMessages larger than MAX_FRAME_PAYLOAD are split
// into fragments and reassembled; every fragment's checksum is verified.
constexpr size_t FRAME_HEADER = 7;
constexpr size_t MAX_FRAME_PAYLOAD = 8192;
constexpr size_t MAX_MESSAGE_SIZE = 1 << 20;
constexpr size_t MAX_SEND_QUEUE_BYTES = 8u << 20;
constexpr uint8_t FRAME_MORE = 0x01;

std::vector<std::vector<uint8_t>> splitIntoFrames(const std::vector<uint8_t>& message);

// Incremental frame reassembler (independent of sockets, unit-testable).
class FrameAssembler {
public:
    // Returns true when a complete message is available in `out`. Throws std::runtime_error on violations.
    bool push(uint8_t flags, uint32_t checksum, const uint8_t* data, size_t len, std::vector<uint8_t>& out);

private:
    std::vector<uint8_t> partial_;
};

class Connection : public std::enable_shared_from_this<Connection> {
public:
    using MessageHandler = std::function<void(std::vector<uint8_t>&&)>;
    using CloseHandler = std::function<void(const std::string&)>;

    explicit Connection(boost::asio::ip::tcp::socket socket);
    ~Connection();

    void start(MessageHandler onMessage, CloseHandler onClose);
    void setIdleTimeout(std::chrono::seconds t) { idleTimeout_ = t; }
    void send(std::vector<uint8_t> message);           // thread-safe
    void close(const std::string& reason = "closed");  // thread-safe; flushes pending writes first
    bool isOpen() const { return open_; }
    const std::string& remoteAddress() const { return remote_; }
    bool isLoopback() const { return loopback_; }
    boost::asio::any_io_executor executor() { return socket_.get_executor(); }

private:
    void readHeader();
    void readBody(size_t len, uint8_t flags);
    void doWrite();
    void armTimer();
    void fail(const std::string& reason);

    boost::asio::ip::tcp::socket socket_;
    boost::asio::steady_timer timer_;
    std::array<uint8_t, FRAME_HEADER> header_{};
    std::vector<uint8_t> body_;
    FrameAssembler assembler_;
    std::deque<std::vector<uint8_t>> writeQueue_;
    size_t queuedBytes_ = 0;
    bool writing_ = false;
    bool open_ = false;
    bool closeAfterWrite_ = false;
    std::chrono::seconds idleTimeout_{0};
    std::string closeReasonPending_;
    std::string remote_;
    bool loopback_ = false;
    MessageHandler onMessage_;
    CloseHandler onClose_;
};

}  // namespace g2d
