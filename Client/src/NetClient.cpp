#include "NetClient.h"

namespace g2d {

namespace asio = boost::asio;
using asio::ip::tcp;

NetClient::~NetClient() { disconnect(); }

void NetClient::push(Event e)
{
	std::lock_guard lock(m_mutex);
	m_events.push_back(std::move(e));
}

bool NetClient::poll(Event& out)
{
	std::lock_guard lock(m_mutex);
	if (m_events.empty()) {
		return false;
	}
	out = std::move(m_events.front());
	m_events.pop_front();
	return true;
}

void NetClient::connect(const std::string& host, uint16_t port)
{
	m_workGuard.emplace(m_ioContext.get_executor());
	m_thread = std::thread([this] { m_ioContext.run(); });
	m_resolver.async_resolve(
	    host, std::to_string(port), [this](boost::system::error_code ec, tcp::resolver::results_type results) {
		    if (ec) {
			    return push({Event::Type::Disconnected, {}, "Cannot resolve host: " + ec.message()});
		    }
		    auto socket = std::make_shared<tcp::socket>(m_ioContext);
		    asio::async_connect(*socket, results, [this, socket](boost::system::error_code ec2, const tcp::endpoint&) {
			    if (ec2) {
				    return push({Event::Type::Disconnected, {}, "Cannot connect: " + ec2.message()});
			    }
			    m_connection = std::make_shared<Connection>(std::move(*socket));
			    m_connection->start(
			        [this](std::vector<uint8_t>&& m) {
				        m_bytesReceived += m.size();
				        push({Event::Type::Message, std::move(m), {}});
			        },
			        [this](const std::string& reason) { push({Event::Type::Disconnected, {}, reason}); });
			    push({Event::Type::Connected, {}, {}});
		    });
	    });
}

void NetClient::send(NetworkMessage&& w)
{
	asio::post(m_ioContext, [this, buf = std::move(w.data())]() mutable {
		if (m_connection) {
			m_connection->send(std::move(buf));
		}
	});
}

void NetClient::disconnect()
{
	if (!m_thread.joinable()) {
		return;
	}
	asio::post(m_ioContext, [this] {
		if (m_connection) {
			m_connection->close("client disconnect");
		}
		m_resolver.cancel();
	});
	m_workGuard.reset();
	// give the close a moment to flush, then stop
	auto t = std::make_shared<asio::steady_timer>(m_ioContext, std::chrono::milliseconds(100));
	t->async_wait([this, t](auto) { m_ioContext.stop(); });
	m_thread.join();
	m_connection.reset();
}

} // namespace g2d
