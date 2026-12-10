#pragma once
#include <array>
#include <boost/asio.hpp>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace g2d {

// Framing (length header extended with fragmentation):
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
class FrameAssembler
{
public:
	// Returns true when a complete message is available in `out`. Throws std::runtime_error on violations.
	bool push(uint8_t flags, uint32_t checksum, const uint8_t* data, size_t length, std::vector<uint8_t>& out);

private:
	std::vector<uint8_t> m_partial;
};

class Connection : public std::enable_shared_from_this<Connection>
{
public:
	using MessageHandler = std::function<void(std::vector<uint8_t>&&)>;
	using CloseHandler = std::function<void(const std::string&)>;

	explicit Connection(boost::asio::ip::tcp::socket socket);
	~Connection();

	void start(MessageHandler onMessage, CloseHandler onClose);
	void setIdleTimeout(std::chrono::seconds timeout) { m_idleTimeout = timeout; }
	void send(std::vector<uint8_t> message);          // thread-safe
	void close(const std::string& reason = "closed"); // thread-safe; flushes pending writes first
	bool isOpen() const { return m_open; }
	const std::string& remoteAddress() const { return m_remote; }
	bool isLoopback() const { return m_loopback; }
	boost::asio::any_io_executor executor() { return m_socket.get_executor(); }

private:
	void readHeader();
	void readBody(size_t length, uint8_t flags);
	void doWrite();
	void armTimer();
	void fail(const std::string& reason);

	boost::asio::ip::tcp::socket m_socket;
	boost::asio::steady_timer m_timer;
	std::array<uint8_t, FRAME_HEADER> m_header{};
	std::vector<uint8_t> m_body;
	FrameAssembler m_assembler;
	std::deque<std::vector<uint8_t>> m_writeQueue;
	size_t m_queuedBytes = 0;
	bool m_writing = false;
	bool m_open = false;
	bool m_closeAfterWrite = false;
	std::chrono::seconds m_idleTimeout{0};
	std::string m_closeReasonPending;
	std::string m_remote;
	bool m_loopback = false;
	MessageHandler m_onMessage;
	CloseHandler m_onClose;
};

} // namespace g2d
