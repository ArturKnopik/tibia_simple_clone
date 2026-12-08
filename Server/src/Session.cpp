#include "Session.h"

#include "Core/Log.h"
#include "Game.h"
#include "Protocol/Protocol.h"

namespace g2d {

namespace asio = boost::asio;

Session::Session(std::shared_ptr<Connection> conn, Game& game, const AccountStore& accounts, asio::thread_pool& workers)
    : conn_(std::move(conn)), game_(game), accounts_(accounts), workers_(workers) {}

Session::~Session() = default;

void Session::start() {
    auto self = shared_from_this();
    conn_->start([self](std::vector<uint8_t>&& m) { self->onMessage(std::move(m)); },
                 [self](const std::string& reason) { self->onClose(reason); });
}

void Session::sendRaw(std::vector<uint8_t> message) {
    conn_->send(std::move(message));
}

void Session::kick(const std::string& reason) {
    auto w = message(ServerOp::Disconnect);
    w.addString(reason);
    conn_->send(std::move(w.data()));
    conn_->close(reason);
}

bool Session::rateLimited() {
    const auto now = std::chrono::steady_clock::now();
    if (now - windowStart_ > std::chrono::seconds(1)) {
        windowStart_ = now;
        windowCount_ = 0;
    }
    return ++windowCount_ > 100;
}

void Session::onClose(const std::string& reason) {
    if (state_ == State::Closed) {
        return;
    }
    log::info("Connection {} closed: {}", conn_->remoteAddress(), reason);
    if (playerId_) {
        game_.leaveWorld(playerId_);
    }
    playerId_ = 0;
    if (claimed_) {
        game_.releaseAccount(account_.email);
    }
    claimed_ = false;
    state_ = State::Closed;
}

namespace {

Direction readDirection(NetworkMessage& r) {
    const uint8_t d = r.getByte();
    r.expectEnd();
    if (!isValidDirection(d)) {
        throw ProtocolError("bad direction");
    }
    return static_cast<Direction>(d);
}

}  // namespace

void Session::onMessage(std::vector<uint8_t>&& msg) {
    if (state_ == State::Closed) {
        return;
    }
    if (rateLimited()) {
        kick("Too many requests.");
        return;
    }
    try {
        NetworkMessage r(msg);
        const auto op = static_cast<ClientOp>(r.getOpcode());
        if (op == ClientOp::Ping) {
            r.expectEnd();
            sendRaw(message(ServerOp::Pong).data());
            return;
        }
        if (state_ == State::InGame) {
            handleGameMessage(op, r);
        } else {
            handleLobbyMessage(op, r);
        }
    } catch (const ProtocolError& e) {
        log::warn("Protocol violation from {}: {}", conn_->remoteAddress(), e.what());
        kick("Protocol error.");
    }
}

// Messages allowed before the player entered the world.
void Session::handleLobbyMessage(ClientOp op, NetworkMessage& r) {
    switch (state_) {
        case State::AwaitLogin:
            if (op != ClientOp::LoginRequest) {
                throw ProtocolError("expected login");
            }
            handleLogin(r);
            return;
        case State::Authenticating:
            throw ProtocolError("login in progress");
        case State::Authenticated:
            if (op == ClientOp::Logout) {
                kick("Logged out.");
                return;
            }
            if (op != ClientOp::EnterWorldRequest) {
                throw ProtocolError("expected enter world");
            }
            r.expectEnd();
            handleEnterWorld();
            return;
        case State::InGame:
        case State::Closed:
            return;
    }
}

void Session::handleGameMessage(ClientOp op, NetworkMessage& r) {
    switch (op) {
        case ClientOp::Walk:
            game_.playerWalk(playerId_, readDirection(r));
            break;
        case ClientOp::Turn:
            game_.playerTurn(playerId_, readDirection(r));
            break;
        case ClientOp::Use: {
            const Position p = r.getPosition();
            r.expectEnd();
            game_.playerUse(playerId_, p);
            break;
        }
        case ClientOp::Say: {
            const std::string text = r.getString(255);
            r.expectEnd();
            game_.playerSay(playerId_, text);
            break;
        }
        case ClientOp::Attack: {
            const uint32_t id = r.get<uint32_t>();
            r.expectEnd();
            game_.playerAttack(playerId_, id);
            break;
        }
        case ClientOp::Logout:
            kick("Logged out.");
            break;
        default:
            throw ProtocolError("unexpected opcode");
    }
}

void Session::handleLogin(NetworkMessage& r) {
    const uint16_t version = r.get<uint16_t>();
    std::string email = r.getString(254);
    std::string password = r.getString(128);
    r.expectEnd();
    if (version != PROTOCOL_VERSION) {
        auto w = message(ServerOp::LoginResponse);
        w.addByte(0);
        w.addString("Client version mismatch.");
        w.addString("");
        w.add<uint32_t>(0);
        sendRaw(std::move(w.data()));
        conn_->close("version mismatch");
        return;
    }
    if (!AccountStore::isValidEmail(AccountStore::normalizeEmail(email)) || password.empty()) {
        loginResult(std::nullopt);
        return;
    }
    state_ = State::Authenticating;
    // Argon2id verification is deliberately slow: run it off the game thread.
    auto self = shared_from_this();
    asio::post(workers_, [self, email = std::move(email), password = std::move(password)]() mutable {
        auto acc = self->accounts_.authenticate(email, password);
        std::fill(password.begin(), password.end(), '\0');
        asio::post(self->conn_->executor(), [self, acc = std::move(acc)]() mutable { self->loginResult(std::move(acc)); });
    });
}

void Session::loginResult(std::optional<Account> account) {
    if (state_ == State::Closed) {
        return;
    }
    auto w = message(ServerOp::LoginResponse);
    if (!account) {
        ++loginFailures_;
        log::info("Failed login attempt from {}", conn_->remoteAddress());
        w.addByte(0);
        w.addString("Invalid email or password.");
        w.addString("");
        w.add<uint32_t>(0);
        sendRaw(std::move(w.data()));
        state_ = State::AwaitLogin;
        if (loginFailures_ >= game_.config().maxLoginAttempts) {
            conn_->close("too many failed logins");
        }
        return;
    }
    if (!game_.claimAccount(account->email)) {
        w.addByte(0);
        w.addString("This account is already logged in.");
        w.addString("");
        w.add<uint32_t>(0);
        sendRaw(std::move(w.data()));
        state_ = State::AwaitLogin;
        return;
    }
    claimed_ = true;
    account_ = std::move(*account);
    state_ = State::Authenticated;
    log::info("Account login ok: {} -> character {}", account_.email, account_.characterName);
    w.addByte(1);
    w.addString("");
    w.addString(account_.characterName);
    w.add<uint32_t>(game_.items().hash());
    sendRaw(std::move(w.data()));
    auto cd = message(ServerOp::CharacterData);
    cd.addString(account_.characterName);
    cd.add<uint16_t>(account_.outfit);
    sendRaw(std::move(cd.data()));
}

void Session::handleEnterWorld() {
    std::string error;
    Player* p = game_.enterWorld(shared_from_this(), account_, error);
    if (!p) {
        auto w = message(ServerOp::EnterWorldResponse);
        w.addByte(0);
        w.addString(error);
        w.add<uint32_t>(0);
        w.addString("");
        w.addString("");
        sendRaw(std::move(w.data()));
        return;
    }
    playerId_ = p->id();
    state_ = State::InGame;
}

}  // namespace g2d
