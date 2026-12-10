#pragma once
#include "Core/Position.h"

#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace g2d {

struct ProtocolError : std::runtime_error
{
	using std::runtime_error::runtime_error;
};

// Binary network message in the style of The Forgotten Server's NetworkMessage.
// Body layout: [uint32 opcode (action)][fields...], little-endian.
// Writing appends; reading is bounds-checked and throws ProtocolError on malformed/truncated input.
class NetworkMessage
{
public:
	using Opcode = uint32_t;

	NetworkMessage() = default;
	explicit NetworkMessage(std::span<const uint8_t> data) : m_buffer(data.begin(), data.end()) {}
	explicit NetworkMessage(std::vector<uint8_t>&& data) : m_buffer(std::move(data)) {}

	// ---- writing
	void addByte(uint8_t value) { m_buffer.push_back(value); }
	template <class T>
	void add(T value)
	{
		static_assert(std::is_integral_v<T>);
		using U = std::make_unsigned_t<T>;
		U unsignedValue = static_cast<U>(value);
		for (size_t i = 0; i < sizeof(U); ++i) {
			m_buffer.push_back(uint8_t(unsignedValue >> (8 * i)));
		}
	}
	void addOpcode(Opcode opcode) { add<uint32_t>(opcode); }
	void addString(const std::string& text)
	{
		if (text.size() > 0xFFFF) {
			throw ProtocolError("string too long");
		}
		add<uint16_t>(uint16_t(text.size()));
		m_buffer.insert(m_buffer.end(), text.begin(), text.end());
	}
	void addPosition(const Position& position)
	{
		add<uint16_t>(position.x);
		add<uint16_t>(position.y);
		addByte(position.z);
	}
	void addBytes(const uint8_t* bytes, size_t count) { m_buffer.insert(m_buffer.end(), bytes, bytes + count); }

	// ---- reading
	uint8_t getByte()
	{
		need(1);
		return m_buffer[m_readPosition++];
	}
	template <class T>
	T get()
	{
		static_assert(std::is_integral_v<T>);
		using U = std::make_unsigned_t<T>;
		need(sizeof(U));
		U unsignedValue = 0;
		for (size_t i = 0; i < sizeof(U); ++i) {
			unsignedValue |= U(U(m_buffer[m_readPosition + i]) << (8 * i));
		}
		m_readPosition += sizeof(U);
		return static_cast<T>(unsignedValue);
	}
	Opcode getOpcode() { return get<uint32_t>(); }
	std::string getString(size_t maxLength = 4096)
	{
		const uint16_t length = get<uint16_t>();
		if (length > maxLength) {
			throw ProtocolError("string exceeds limit");
		}
		need(length);
		std::string text(reinterpret_cast<const char*>(m_buffer.data() + m_readPosition), length);
		m_readPosition += length;
		return text;
	}
	Position getPosition()
	{
		Position position;
		position.x = get<uint16_t>();
		position.y = get<uint16_t>();
		position.z = getByte();
		if (position.z > MAX_Z) {
			throw ProtocolError("invalid z");
		}
		return position;
	}
	size_t remaining() const { return m_buffer.size() - m_readPosition; }
	void expectEnd() const
	{
		if (remaining()) {
			throw ProtocolError("trailing bytes");
		}
	}

	std::vector<uint8_t>& data() { return m_buffer; }
	const std::vector<uint8_t>& data() const { return m_buffer; }
	size_t size() const { return m_buffer.size(); }

private:
	void need(size_t byteCount) const
	{
		if (m_buffer.size() - m_readPosition < byteCount) {
			throw ProtocolError("truncated message");
		}
	}
	std::vector<uint8_t> m_buffer;
	size_t m_readPosition = 0;
};

uint32_t adler32(const uint8_t* data, size_t length);

} // namespace g2d
