#pragma once
#include "Network/Connection.h"
#include "Network/NetworkMessage.h"

#include <boost/asio.hpp>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace g2d {

// Runs Boost.Asio on a background thread and hands complete messages to the render thread via a queue.
class NetClient
{
public:
	struct Event
	{
		enum class Type
		{
			Connected,
			Message,
			Disconnected
		} type;
		std::vector<uint8_t> data;
		std::string reason;
	};

	NetClient() = default;
	~NetClient();
	NetClient(const NetClient&) = delete;
	NetClient& operator=(const NetClient&) = delete;

	void connect(const std::string& host, uint16_t port);
	void send(NetworkMessage&& outgoingMessage);
	void disconnect();
	bool poll(Event& out);
	size_t bytesReceived() const { return m_bytesReceived; }

private:
	void push(Event event);

	boost::asio::io_context m_ioContext;
	std::optional<boost::asio::executor_work_guard<boost::asio::io_context::executor_type>> m_workGuard;
	std::thread m_thread;
	std::shared_ptr<Connection> m_connection;
	boost::asio::ip::tcp::resolver m_resolver{m_ioContext};
	std::mutex m_mutex;
	std::deque<Event> m_events;
	std::atomic<size_t> m_bytesReceived{0};
};

} // namespace g2d
