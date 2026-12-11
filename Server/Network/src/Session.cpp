#include "Session.h"

#include "Core/Log.h"
#include "Game.h"
#include "Protocol/Protocol.h"

namespace g2d {

namespace asio = boost::asio;

Session::Session(std::shared_ptr<Connection> connection, Game& game, const AccountStore& accounts,
                 asio::thread_pool& workers) :
    m_connection(std::move(connection)), m_game(game), m_accounts(accounts), m_workers(workers)
{}

Session::~Session() = default;

void Session::start()
{
	auto self = shared_from_this();
	m_connection->start([self](std::vector<uint8_t>&& messageBytes) { self->onMessage(std::move(messageBytes)); },
	                    [self](const std::string& reason) { self->onClose(reason); });
}

void Session::sendRaw(std::vector<uint8_t> message) { m_connection->send(std::move(message)); }

void Session::kick(const std::string& reason)
{
	auto outgoingMessage = message(ServerOp::Disconnect);
	outgoingMessage.addString(reason);
	m_connection->send(std::move(outgoingMessage.data()));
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

Direction readDirection(NetworkMessage& incomingMessage)
{
	const uint8_t directionValue = incomingMessage.getByte();
	incomingMessage.expectEnd();
	if (!isValidDirection(directionValue)) {
		throw ProtocolError("bad direction");
	}
	return static_cast<Direction>(directionValue);
}

} // namespace

void Session::onMessage(std::vector<uint8_t>&& messageBytes)
{
	if (m_state == State::Closed) {
		return;
	}
	if (rateLimited()) {
		kick("Too many requests.");
		return;
	}
	try {
		NetworkMessage incomingMessage(messageBytes);
		const auto operation = static_cast<ClientOp>(incomingMessage.getOpcode());
		if (operation == ClientOp::Ping) {
			incomingMessage.expectEnd();
			sendRaw(message(ServerOp::Pong).data());
			return;
		}
		if (m_state == State::InGame) {
			handleGameMessage(operation, incomingMessage);
		} else {
			handleLobbyMessage(operation, incomingMessage);
		}
	} catch (const ProtocolError& exception) {
		log::warn("Protocol violation from {}: {}", m_connection->remoteAddress(), exception.what());
		kick("Protocol error.");
	}
}

// Messages allowed before the player entered the world.
void Session::handleLobbyMessage(ClientOp operation, NetworkMessage& incomingMessage)
{
	switch (m_state) {
		case State::AwaitLogin:
			if (operation != ClientOp::LoginRequest) {
				throw ProtocolError("expected login");
			}
			handleLogin(incomingMessage);
			return;
		case State::Authenticating:
			throw ProtocolError("login in progress");
		case State::Authenticated:
			if (operation == ClientOp::Logout) {
				kick("Logged out.");
				return;
			}
			if (operation != ClientOp::EnterWorldRequest) {
				throw ProtocolError("expected enter world");
			}
			incomingMessage.expectEnd();
			handleEnterWorld();
			return;
		case State::InGame:
		case State::Closed:
			return;
	}
}

void Session::handleGameMessage(ClientOp operation, NetworkMessage& incomingMessage)
{
	switch (operation) {
		case ClientOp::Walk:
			m_game.playerWalk(m_playerId, readDirection(incomingMessage));
			break;
		case ClientOp::Turn:
			m_game.playerTurn(m_playerId, readDirection(incomingMessage));
			break;
		case ClientOp::Use: {
			const Position position = incomingMessage.getPosition();
			incomingMessage.expectEnd();
			m_game.playerUse(m_playerId, position);
			break;
		}
		case ClientOp::Say: {
			const std::string text = incomingMessage.getString(255);
			incomingMessage.expectEnd();
			m_game.playerSay(m_playerId, text);
			break;
		}
		case ClientOp::Attack: {
			const uint32_t id = incomingMessage.get<uint32_t>();
			incomingMessage.expectEnd();
			m_game.playerAttack(m_playerId, id);
			break;
		}
		case ClientOp::MoveItem: {
			const ItemLocation from = readItemLocation(incomingMessage);
			const ItemLocation to = readItemLocation(incomingMessage);
			const uint16_t count = incomingMessage.get<uint16_t>();
			incomingMessage.expectEnd();
			m_game.playerMoveItem(m_playerId, from, to, count);
			break;
		}
		case ClientOp::UseInventoryItem: {
			const ItemLocation location = readItemLocation(incomingMessage);
			incomingMessage.expectEnd();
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

void Session::handleLogin(NetworkMessage& incomingMessage)
{
	const uint16_t version = incomingMessage.get<uint16_t>();
	std::string login = incomingMessage.getString(254);
	std::string password = incomingMessage.getString(128);
	incomingMessage.expectEnd();
	if (version != PROTOCOL_VERSION) {
		auto outgoingMessage = message(ServerOp::LoginResponse);
		outgoingMessage.addByte(0);
		outgoingMessage.addString("Client version mismatch.");
		outgoingMessage.addString("");
		outgoingMessage.add<uint32_t>(0);
		sendRaw(std::move(outgoingMessage.data()));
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
	auto outgoingMessage = message(ServerOp::LoginResponse);
	if (!account) {
		++m_loginFailures;
		log::info("Failed login attempt from {}", m_connection->remoteAddress());
		outgoingMessage.addByte(0);
		outgoingMessage.addString("Invalid login or password.");
		outgoingMessage.addString("");
		outgoingMessage.add<uint32_t>(0);
		sendRaw(std::move(outgoingMessage.data()));
		m_state = State::AwaitLogin;
		if (m_loginFailures >= m_game.config().maxLoginAttempts) {
			m_connection->close("too many failed logins");
		}
		return;
	}
	if (!m_game.claimAccount(account->login)) {
		outgoingMessage.addByte(0);
		outgoingMessage.addString("This account is already logged in.");
		outgoingMessage.addString("");
		outgoingMessage.add<uint32_t>(0);
		sendRaw(std::move(outgoingMessage.data()));
		m_state = State::AwaitLogin;
		return;
	}
	m_claimed = true;
	m_account = std::move(*account);
	m_state = State::Authenticated;
	log::info("Account login ok: {} -> character {}", m_account.login, m_account.characterName);
	outgoingMessage.addByte(1);
	outgoingMessage.addString("");
	outgoingMessage.addString(m_account.characterName);
	outgoingMessage.add<uint32_t>(m_game.assets().hash());
	sendRaw(std::move(outgoingMessage.data()));
	auto characterData = message(ServerOp::CharacterData);
	characterData.addString(m_account.characterName);
	characterData.add<uint16_t>(m_account.outfit);
	sendRaw(std::move(characterData.data()));
}

void Session::handleEnterWorld()
{
	std::string error;
	Player* player = m_game.enterWorld(shared_from_this(), m_account, error);
	if (!player) {
		auto outgoingMessage = message(ServerOp::EnterWorldResponse);
		outgoingMessage.addByte(0);
		outgoingMessage.addString(error);
		outgoingMessage.add<uint32_t>(0);
		outgoingMessage.addString("");
		outgoingMessage.addString("");
		sendRaw(std::move(outgoingMessage.data()));
		return;
	}
	m_playerId = player->id();
	m_state = State::InGame;
}

} // namespace g2d
