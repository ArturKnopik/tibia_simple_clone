#include "Session.h"

#include "Core/Log.h"
#include "Game.h"
#include "Protocol/Protocol.h"

namespace g2d {

namespace asio = boost::asio;

Session::Session(std::shared_ptr<Connection> conn, Game& game, const AccountStore& accounts,
                 asio::thread_pool& workers) :
    m_connection(std::move(conn)), m_game(game), m_accounts(accounts), m_workers(workers)
{}

Session::~Session() = default;

void Session::start()
{
	auto self = shared_from_this();
	m_connection->start([self](std::vector<uint8_t>&& m) { self->onMessage(std::move(m)); },
	                    [self](const std::string& reason) { self->onClose(reason); });
}

void Session::sendRaw(std::vector<uint8_t> message) { m_connection->send(std::move(message)); }

void Session::kick(const std::string& reason)
{
	auto w = message(ServerOp::Disconnect);
	w.addString(reason);
	m_connection->send(std::move(w.data()));
	m_connection->close(reason);
}

bool Session::rateLimited()
{
	const auto now = std::chrono::steady_clock::now();
	if (now - m_windowStart > std::chrono::seconds(1)) {
		m_windowStart = now;
		m_windowCount = 0;
	}
	return ++m_windowCount > 100;
}

void Session::onClose(const std::string& reason)
{
	if (m_state == State::Closed) {
		return;
	}
	log::info("Connection {} closed: {}", m_connection->remoteAddress(), reason);
	if (m_playerId) {
		m_game.leaveWorld(m_playerId);
	}
	m_playerId = 0;
	if (m_claimed) {
		m_game.releaseAccount(m_account.login);
	}
	m_claimed = false;
	m_state = State::Closed;
}

namespace {

Direction readDirection(NetworkMessage& r)
{
	const uint8_t d = r.getByte();
	r.expectEnd();
	if (!isValidDirection(d)) {
		throw ProtocolError("bad direction");
	}
	return static_cast<Direction>(d);
}

} // namespace

void Session::onMessage(std::vector<uint8_t>&& msg)
{
	if (m_state == State::Closed) {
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
		if (m_state == State::InGame) {
			handleGameMessage(op, r);
		} else {
			handleLobbyMessage(op, r);
		}
	} catch (const ProtocolError& e) {
		log::warn("Protocol violation from {}: {}", m_connection->remoteAddress(), e.what());
		kick("Protocol error.");
	}
}

// Messages allowed before the player entered the world.
void Session::handleLobbyMessage(ClientOp op, NetworkMessage& r)
{
	switch (m_state) {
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

void Session::handleGameMessage(ClientOp op, NetworkMessage& r)
{
	switch (op) {
		case ClientOp::Walk:
			m_game.playerWalk(m_playerId, readDirection(r));
			break;
		case ClientOp::Turn:
			m_game.playerTurn(m_playerId, readDirection(r));
			break;
		case ClientOp::Use: {
			const Position p = r.getPosition();
			r.expectEnd();
			m_game.playerUse(m_playerId, p);
			break;
		}
		case ClientOp::Say: {
			const std::string text = r.getString(255);
			r.expectEnd();
			m_game.playerSay(m_playerId, text);
			break;
		}
		case ClientOp::Attack: {
			const uint32_t id = r.get<uint32_t>();
			r.expectEnd();
			m_game.playerAttack(m_playerId, id);
			break;
		}
		case ClientOp::MoveItem: {
			const ItemLocation from = readItemLocation(r);
			const ItemLocation to = readItemLocation(r);
			const uint16_t count = r.get<uint16_t>();
			r.expectEnd();
			m_game.playerMoveItem(m_playerId, from, to, count);
			break;
		}
		case ClientOp::UseInventoryItem: {
			const ItemLocation location = readItemLocation(r);
			r.expectEnd();
			m_game.playerUseItem(m_playerId, location);
			break;
		}
		case ClientOp::Logout:
			kick("Logged out.");
			break;
		default:
			throw ProtocolError("unexpected opcode");
	}
}

void Session::handleLogin(NetworkMessage& r)
{
	const uint16_t version = r.get<uint16_t>();
	std::string login = r.getString(254);
	std::string password = r.getString(128);
	r.expectEnd();
	if (version != PROTOCOL_VERSION) {
		auto w = message(ServerOp::LoginResponse);
		w.addByte(0);
		w.addString("Client version mismatch.");
		w.addString("");
		w.add<uint32_t>(0);
		sendRaw(std::move(w.data()));
		m_connection->close("version mismatch");
		return;
	}
	if (!AccountStore::isValidLogin(login) || password.empty()) {
		loginResult(std::nullopt);
		return;
	}
	m_state = State::Authenticating;
	// Account lookup runs off the game thread.
	auto self = shared_from_this();
	asio::post(m_workers, [self, login = std::move(login), password = std::move(password)]() mutable {
		auto acc = self->m_accounts.authenticate(login, password);
		std::fill(password.begin(), password.end(), '\0');
		asio::post(self->m_connection->executor(),
		           [self, acc = std::move(acc)]() mutable { self->loginResult(std::move(acc)); });
	});
}

void Session::loginResult(std::optional<Account> account)
{
	if (m_state == State::Closed) {
		return;
	}
	auto w = message(ServerOp::LoginResponse);
	if (!account) {
		++m_loginFailures;
		log::info("Failed login attempt from {}", m_connection->remoteAddress());
		w.addByte(0);
		w.addString("Invalid login or password.");
		w.addString("");
		w.add<uint32_t>(0);
		sendRaw(std::move(w.data()));
		m_state = State::AwaitLogin;
		if (m_loginFailures >= m_game.config().maxLoginAttempts) {
			m_connection->close("too many failed logins");
		}
		return;
	}
	if (!m_game.claimAccount(account->login)) {
		w.addByte(0);
		w.addString("This account is already logged in.");
		w.addString("");
		w.add<uint32_t>(0);
		sendRaw(std::move(w.data()));
		m_state = State::AwaitLogin;
		return;
	}
	m_claimed = true;
	m_account = std::move(*account);
	m_state = State::Authenticated;
	log::info("Account login ok: {} -> character {}", m_account.login, m_account.characterName);
	w.addByte(1);
	w.addString("");
	w.addString(m_account.characterName);
	w.add<uint32_t>(m_game.items().hash());
	sendRaw(std::move(w.data()));
	auto cd = message(ServerOp::CharacterData);
	cd.addString(m_account.characterName);
	cd.add<uint16_t>(m_account.outfit);
	sendRaw(std::move(cd.data()));
}

void Session::handleEnterWorld()
{
	std::string error;
	Player* p = m_game.enterWorld(shared_from_this(), m_account, error);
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
	m_playerId = p->id();
	m_state = State::InGame;
}

} // namespace g2d
