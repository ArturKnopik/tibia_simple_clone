#include "Network/Connection.h"

#include "Network/NetworkMessage.h"

#include <stdexcept>

namespace g2d {

namespace asio = boost::asio;

std::vector<std::vector<uint8_t>> splitIntoFrames(const std::vector<uint8_t>& message)
{
	if (message.size() > MAX_MESSAGE_SIZE) {
		throw std::runtime_error("message too large");
	}
	std::vector<std::vector<uint8_t>> frames;
	size_t offset = 0;
	do {
		const size_t payloadLength = std::min(MAX_FRAME_PAYLOAD, message.size() - offset);
		const bool more = offset + payloadLength < message.size();
		std::vector<uint8_t> frame(FRAME_HEADER + payloadLength);
		frame[0] = uint8_t(payloadLength);
		frame[1] = uint8_t(payloadLength >> 8);
		frame[2] = more ? FRAME_MORE : 0;
		const uint32_t sum = adler32(message.data() + offset, payloadLength);
		for (int i = 0; i < 4; ++i) {
			frame[3 + i] = uint8_t(sum >> (8 * i));
		}
		std::copy(message.begin() + std::ptrdiff_t(offset), message.begin() + std::ptrdiff_t(offset + payloadLength),
		          frame.begin() + FRAME_HEADER);
		frames.push_back(std::move(frame));
		offset += payloadLength;
	} while (offset < message.size());
	return frames;
}

uint32_t adler32(const uint8_t* data, size_t length)
{
	uint32_t lowSum = 1, highSum = 0;
	while (length > 0) {
		size_t blockLength = std::min<size_t>(length, 5552);
		length -= blockLength;
		while (blockLength--) {
			lowSum += *data++;
			highSum += lowSum;
		}
		lowSum %= 65521;
		highSum %= 65521;
	}
	return (highSum << 16) | lowSum;
}

bool FrameAssembler::push(uint8_t flags, uint32_t checksum, const uint8_t* data, size_t length,
                          std::vector<uint8_t>& out)
{
	if (flags & ~FRAME_MORE) {
		throw std::runtime_error("unknown frame flags");
	}
	if (adler32(data, length) != checksum) {
		throw std::runtime_error("checksum mismatch");
	}
	if (length > MAX_FRAME_PAYLOAD) {
		throw std::runtime_error("frame too large");
	}
	if (m_partial.size() + length > MAX_MESSAGE_SIZE) {
		throw std::runtime_error("message too large");
	}
	m_partial.insert(m_partial.end(), data, data + length);
	if (flags & FRAME_MORE) {
		return false;
	}
	if (m_partial.empty()) {
		throw std::runtime_error("empty message");
	}
	out = std::move(m_partial);
	m_partial.clear();
	return true;
}

Connection::Connection(asio::ip::tcp::socket socket) : m_socket(std::move(socket)), m_timer(m_socket.get_executor())
{
	boost::system::error_code errorCode;
	auto endpoint = m_socket.remote_endpoint(errorCode);
	if (!errorCode) {
		m_remote = endpoint.address().to_string() + ":" + std::to_string(endpoint.port());
		auto address = endpoint.address();
		m_loopback =
		    address.is_loopback() || (address.is_v6() && address.to_v6().is_v4_mapped() &&
		                              asio::ip::make_address_v4(asio::ip::v4_mapped, address.to_v6()).is_loopback());
	}
	m_socket.set_option(asio::ip::tcp::no_delay(true), errorCode);
}

Connection::~Connection() = default;

void Connection::start(MessageHandler onMessage, CloseHandler onClose)
{
	m_onMessage = std::move(onMessage);
	m_onClose = std::move(onClose);
	m_open = true;
	armTimer();
	readHeader();
}

void Connection::armTimer()
{
	if (m_idleTimeout.count() == 0) {
		return;
	}
	m_timer.expires_after(m_idleTimeout);
	m_timer.async_wait([self = shared_from_this()](boost::system::error_code errorCode) {
		if (!errorCode) {
			self->fail("idle timeout");
		}
	});
}

void Connection::readHeader()
{
	asio::async_read(m_socket, asio::buffer(m_header),
	                 [self = shared_from_this()](boost::system::error_code errorCode, size_t) {
		                 if (errorCode) {
			                 return self->fail(errorCode == asio::error::eof ? "disconnected" : errorCode.message());
		                 }
		                 const size_t length = size_t(self->m_header[0]) | (size_t(self->m_header[1]) << 8);
		                 if (length > MAX_FRAME_PAYLOAD) {
			                 return self->fail("frame too large");
		                 }
		                 self->readBody(length, self->m_header[2]);
	                 });
}

void Connection::readBody(size_t length, uint8_t flags)
{
	m_body.resize(length);
	uint32_t checksum = 0;
	for (int i = 0; i < 4; ++i) {
		checksum |= uint32_t(m_header[3 + i]) << (8 * i);
	}
	asio::async_read(m_socket, asio::buffer(m_body),
	                 [self = shared_from_this(), flags, checksum](boost::system::error_code errorCode, size_t) {
		                 if (errorCode) {
			                 return self->fail(errorCode.message());
		                 }
		                 self->armTimer();
		                 std::vector<uint8_t> assembledMessage;
		                 try {
			                 if (self->m_assembler.push(flags, checksum, self->m_body.data(), self->m_body.size(),
			                                            assembledMessage) &&
			                     self->m_onMessage) {
				                 self->m_onMessage(std::move(assembledMessage));
			                 }
		                 } catch (const std::exception& exception) {
			                 return self->fail(std::string("protocol: ") + exception.what());
		                 }
		                 if (self->m_open) {
			                 self->readHeader();
		                 }
	                 });
}

void Connection::send(std::vector<uint8_t> message)
{
	asio::post(m_socket.get_executor(), [self = shared_from_this(), queuedMessage = std::move(message)]() mutable {
		if (!self->m_open || self->m_closeAfterWrite) {
			return;
		}
		std::vector<std::vector<uint8_t>> frames;
		try {
			frames = splitIntoFrames(queuedMessage);
		} catch (const std::exception& exception) {
			return self->fail(exception.what());
		}
		for (auto& frame : frames) {
			self->m_queuedBytes += frame.size();
			self->m_writeQueue.push_back(std::move(frame));
		}
		if (self->m_queuedBytes > MAX_SEND_QUEUE_BYTES) {
			return self->fail("send queue overflow");
		}
		if (!self->m_writing) {
			self->doWrite();
		}
	});
}

void Connection::doWrite()
{
	if (m_writeQueue.empty()) {
		m_writing = false;
		if (m_closeAfterWrite) {
			fail(m_closeReasonPending);
		}
		return;
	}
	m_writing = true;
	asio::async_write(m_socket, asio::buffer(m_writeQueue.front()),
	                  [self = shared_from_this()](boost::system::error_code errorCode, size_t bytesWritten) {
		                  if (errorCode || !self->m_open) {
			                  self->m_writing = false;
			                  return self->fail(errorCode ? errorCode.message() : "closed");
		                  }
		                  self->m_queuedBytes -= bytesWritten;
		                  self->m_writeQueue.pop_front();
		                  self->doWrite();
	                  });
}

void Connection::close(const std::string& reason)
{
	asio::post(m_socket.get_executor(), [self = shared_from_this(), reason] {
		if (!self->m_open) {
			return;
		}
		self->m_closeAfterWrite = true;
		self->m_closeReasonPending = reason;
		if (!self->m_writing) {
			self->fail(reason);
		}
	});
}

void Connection::fail(const std::string& reason)
{
	if (!m_open) {
		return;
	}
	m_open = false;
	boost::system::error_code errorCode;
	m_timer.cancel();
	m_socket.shutdown(asio::ip::tcp::socket::shutdown_both, errorCode);
	m_socket.close(errorCode);
	if (!m_writing) {
		m_writeQueue.clear(); // an in-flight async_write still references the front buffer
	}
	auto callback = std::move(m_onClose);
	m_onMessage = nullptr;
	if (callback) {
		callback(reason);
	}
}

} // namespace g2d
