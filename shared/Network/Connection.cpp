#include "Network/Connection.h"

#include <stdexcept>

#include "Network/NetworkMessage.h"

namespace g2d {

namespace asio = boost::asio;

std::vector<std::vector<uint8_t>> splitIntoFrames(const std::vector<uint8_t>& message) {
    if (message.size() > MAX_MESSAGE_SIZE) {
        throw std::runtime_error("message too large");
    }
    std::vector<std::vector<uint8_t>> frames;
    size_t off = 0;
    do {
        const size_t n = std::min(MAX_FRAME_PAYLOAD, message.size() - off);
        const bool more = off + n < message.size();
        std::vector<uint8_t> f(FRAME_HEADER + n);
        f[0] = uint8_t(n);
        f[1] = uint8_t(n >> 8);
        f[2] = more ? FRAME_MORE : 0;
        const uint32_t sum = adler32(message.data() + off, n);
        for (int i = 0; i < 4; ++i) {
            f[3 + i] = uint8_t(sum >> (8 * i));
        }
        std::copy(message.begin() + std::ptrdiff_t(off), message.begin() + std::ptrdiff_t(off + n), f.begin() + FRAME_HEADER);
        frames.push_back(std::move(f));
        off += n;
    } while (off < message.size());
    return frames;
}

uint32_t adler32(const uint8_t* data, size_t len) {
    uint32_t a = 1, b = 0;
    while (len > 0) {
        size_t n = std::min<size_t>(len, 5552);
        len -= n;
        while (n--) {
            a += *data++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return (b << 16) | a;
}

bool FrameAssembler::push(uint8_t flags, uint32_t checksum, const uint8_t* data, size_t len, std::vector<uint8_t>& out) {
    if (flags & ~FRAME_MORE) {
        throw std::runtime_error("unknown frame flags");
    }
    if (adler32(data, len) != checksum) {
        throw std::runtime_error("checksum mismatch");
    }
    if (len > MAX_FRAME_PAYLOAD) {
        throw std::runtime_error("frame too large");
    }
    if (partial_.size() + len > MAX_MESSAGE_SIZE) {
        throw std::runtime_error("message too large");
    }
    partial_.insert(partial_.end(), data, data + len);
    if (flags & FRAME_MORE) {
        return false;
    }
    if (partial_.empty()) {
        throw std::runtime_error("empty message");
    }
    out = std::move(partial_);
    partial_.clear();
    return true;
}

Connection::Connection(asio::ip::tcp::socket socket) : socket_(std::move(socket)), timer_(socket_.get_executor()) {
    boost::system::error_code ec;
    auto ep = socket_.remote_endpoint(ec);
    if (!ec) {
        remote_ = ep.address().to_string() + ":" + std::to_string(ep.port());
        auto a = ep.address();
        loopback_ = a.is_loopback() ||
                    (a.is_v6() && a.to_v6().is_v4_mapped() && asio::ip::make_address_v4(asio::ip::v4_mapped, a.to_v6()).is_loopback());
    }
    socket_.set_option(asio::ip::tcp::no_delay(true), ec);
}

Connection::~Connection() = default;

void Connection::start(MessageHandler onMessage, CloseHandler onClose) {
    onMessage_ = std::move(onMessage);
    onClose_ = std::move(onClose);
    open_ = true;
    armTimer();
    readHeader();
}

void Connection::armTimer() {
    if (idleTimeout_.count() == 0) {
        return;
    }
    timer_.expires_after(idleTimeout_);
    timer_.async_wait([self = shared_from_this()](boost::system::error_code ec) {
        if (!ec) {
            self->fail("idle timeout");
        }
    });
}

void Connection::readHeader() {
    asio::async_read(socket_, asio::buffer(header_), [self = shared_from_this()](boost::system::error_code ec, size_t) {
        if (ec) {
            return self->fail(ec == asio::error::eof ? "disconnected" : ec.message());
        }
        const size_t len = size_t(self->header_[0]) | (size_t(self->header_[1]) << 8);
        if (len > MAX_FRAME_PAYLOAD) {
            return self->fail("frame too large");
        }
        self->readBody(len, self->header_[2]);
    });
}

void Connection::readBody(size_t len, uint8_t flags) {
    body_.resize(len);
    uint32_t checksum = 0;
    for (int i = 0; i < 4; ++i) {
        checksum |= uint32_t(header_[3 + i]) << (8 * i);
    }
    asio::async_read(socket_, asio::buffer(body_), [self = shared_from_this(), flags, checksum](boost::system::error_code ec, size_t) {
        if (ec) {
            return self->fail(ec.message());
        }
        self->armTimer();
        std::vector<uint8_t> msg;
        try {
            if (self->assembler_.push(flags, checksum, self->body_.data(), self->body_.size(), msg) && self->onMessage_) {
                self->onMessage_(std::move(msg));
            }
        } catch (const std::exception& e) {
            return self->fail(std::string("protocol: ") + e.what());
        }
        if (self->open_) {
            self->readHeader();
        }
    });
}

void Connection::send(std::vector<uint8_t> message) {
    asio::post(socket_.get_executor(), [self = shared_from_this(), m = std::move(message)]() mutable {
        if (!self->open_ || self->closeAfterWrite_) {
            return;
        }
        std::vector<std::vector<uint8_t>> frames;
        try {
            frames = splitIntoFrames(m);
        } catch (const std::exception& e) {
            return self->fail(e.what());
        }
        for (auto& f : frames) {
            self->queuedBytes_ += f.size();
            self->writeQueue_.push_back(std::move(f));
        }
        if (self->queuedBytes_ > MAX_SEND_QUEUE_BYTES) {
            return self->fail("send queue overflow");
        }
        if (!self->writing_) {
            self->doWrite();
        }
    });
}

void Connection::doWrite() {
    if (writeQueue_.empty()) {
        writing_ = false;
        if (closeAfterWrite_) {
            fail(closeReasonPending_);
        }
        return;
    }
    writing_ = true;
    asio::async_write(socket_, asio::buffer(writeQueue_.front()), [self = shared_from_this()](boost::system::error_code ec, size_t n) {
        if (ec || !self->open_) {
            self->writing_ = false;
            return self->fail(ec ? ec.message() : "closed");
        }
        self->queuedBytes_ -= n;
        self->writeQueue_.pop_front();
        self->doWrite();
    });
}

void Connection::close(const std::string& reason) {
    asio::post(socket_.get_executor(), [self = shared_from_this(), reason] {
        if (!self->open_) {
            return;
        }
        self->closeAfterWrite_ = true;
        self->closeReasonPending_ = reason;
        if (!self->writing_) {
            self->fail(reason);
        }
    });
}

void Connection::fail(const std::string& reason) {
    if (!open_) {
        return;
    }
    open_ = false;
    boost::system::error_code ec;
    timer_.cancel();
    socket_.shutdown(asio::ip::tcp::socket::shutdown_both, ec);
    socket_.close(ec);
    if (!writing_) {
        writeQueue_.clear();  // an in-flight async_write still references the front buffer
    }
    auto cb = std::move(onClose_);
    onMessage_ = nullptr;
    if (cb) {
        cb(reason);
    }
}

}  // namespace g2d
