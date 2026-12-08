#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include "Core/Position.h"

namespace g2d {

struct ProtocolError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Binary network message in the style of The Forgotten Server's NetworkMessage.
// Body layout: [uint32 opcode (action)][fields...], little-endian.
// Writing appends; reading is bounds-checked and throws ProtocolError on malformed/truncated input.
class NetworkMessage {
public:
    using Opcode = uint32_t;

    NetworkMessage() = default;
    explicit NetworkMessage(std::span<const uint8_t> data) : buffer_(data.begin(), data.end()) {}
    explicit NetworkMessage(std::vector<uint8_t>&& data) : buffer_(std::move(data)) {}

    // ---- writing
    void addByte(uint8_t v) { buffer_.push_back(v); }
    template <class T>
    void add(T v) {
        static_assert(std::is_integral_v<T>);
        using U = std::make_unsigned_t<T>;
        U u = static_cast<U>(v);
        for (size_t i = 0; i < sizeof(U); ++i) {
            buffer_.push_back(uint8_t(u >> (8 * i)));
        }
    }
    void addOpcode(Opcode op) { add<uint32_t>(op); }
    void addString(const std::string& s) {
        if (s.size() > 0xFFFF) {
            throw ProtocolError("string too long");
        }
        add<uint16_t>(uint16_t(s.size()));
        buffer_.insert(buffer_.end(), s.begin(), s.end());
    }
    void addPosition(const Position& p) {
        add<uint16_t>(p.x);
        add<uint16_t>(p.y);
        addByte(p.z);
    }
    void addBytes(const uint8_t* d, size_t n) { buffer_.insert(buffer_.end(), d, d + n); }

    // ---- reading
    uint8_t getByte() {
        need(1);
        return buffer_[pos_++];
    }
    template <class T>
    T get() {
        static_assert(std::is_integral_v<T>);
        using U = std::make_unsigned_t<T>;
        need(sizeof(U));
        U u = 0;
        for (size_t i = 0; i < sizeof(U); ++i) {
            u |= U(U(buffer_[pos_ + i]) << (8 * i));
        }
        pos_ += sizeof(U);
        return static_cast<T>(u);
    }
    Opcode getOpcode() { return get<uint32_t>(); }
    std::string getString(size_t maxLen = 4096) {
        const uint16_t n = get<uint16_t>();
        if (n > maxLen) {
            throw ProtocolError("string exceeds limit");
        }
        need(n);
        std::string s(reinterpret_cast<const char*>(buffer_.data() + pos_), n);
        pos_ += n;
        return s;
    }
    Position getPosition() {
        Position p;
        p.x = get<uint16_t>();
        p.y = get<uint16_t>();
        p.z = getByte();
        if (p.z > MAX_Z) {
            throw ProtocolError("invalid z");
        }
        return p;
    }
    size_t remaining() const { return buffer_.size() - pos_; }
    void expectEnd() const {
        if (remaining()) {
            throw ProtocolError("trailing bytes");
        }
    }

    std::vector<uint8_t>& data() { return buffer_; }
    const std::vector<uint8_t>& data() const { return buffer_; }
    size_t size() const { return buffer_.size(); }

private:
    void need(size_t n) const {
        if (buffer_.size() - pos_ < n) {
            throw ProtocolError("truncated message");
        }
    }
    std::vector<uint8_t> buffer_;
    size_t pos_ = 0;
};

uint32_t adler32(const uint8_t* data, size_t len);

}  // namespace g2d
