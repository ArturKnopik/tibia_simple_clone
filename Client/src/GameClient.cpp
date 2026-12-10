// Startup, main loop and network handling of the game client.
#include "GameClient.h"

#include "Core/Log.h"
#include "ui/SidePanel.h"

namespace g2d {

// Default window: the map at 2x plus the side panel (at HUD scale 1).
constexpr unsigned WINDOW_WIDTH = VISIBLE_WIDTH * TILE_PIXELS * 2 + unsigned(ui::SidePanel::WIDTH);
constexpr unsigned WINDOW_HEIGHT = VISIBLE_HEIGHT * TILE_PIXELS * 2;
constexpr unsigned MIN_WINDOW_WIDTH = 480;
constexpr unsigned MIN_WINDOW_HEIGHT = 360;

GameClient::GameClient(ClientOptions options) : m_options(std::move(options)) {}

bool GameClient::loadAssets(std::string& error)
{
	if (!m_types.load(m_options.root / "Data" / "items.json", error) || !m_atlas.load(m_types, m_options.root, error) ||
	    !m_assets.load(m_options.root / "Data" / "assets.json", error)) {
		return false;
	}
	for (const auto& [name, file] : m_assets.sheets) { // outfits, effects, missiles
		if (!m_atlas.loadSheet(name, m_options.root / file, error)) {
			return false;
		}
	}
	loadFont();
	return true;
}

void GameClient::loadFont()
{
	std::vector<std::filesystem::path> fonts;
	std::error_code errorCode;
	for (auto& entry : std::filesystem::directory_iterator(m_options.root / "Assets" / "Fonts", errorCode)) {
		if (entry.path().extension() == ".ttf" || entry.path().extension() == ".otf") {
			fonts.push_back(entry.path());
		}
	}
	fonts.push_back("C:/Windows/Fonts/segoeui.ttf");
	fonts.push_back("C:/Windows/Fonts/arial.ttf");
	fonts.push_back("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
	for (auto& font : fonts) {
		if (std::filesystem::exists(font, errorCode) && m_font.openFromFile(font)) {
			m_hasFont = true;
			return;
		}
	}
	log::warn("No font found (put a .ttf into Assets/Fonts); text will not be shown");
}

int GameClient::run()
{
	std::string error;
	if (!loadAssets(error)) {
		log::error("Asset loading failed: {}", error);
		return 1;
	}
	loadClientSettings();
	createWindow();
	m_world = std::make_unique<ClientWorld>(m_types, m_assets);
	buildUi();
	if (m_options.autoLogin && !m_options.login.empty()) {
		startLogin();
	}
	while (m_window.isOpen()) {
		while (const std::optional event = m_window.pollEvent()) {
			handleEvent(*event);
		}
		if (m_windowDirty) {
			createWindow();
		}
		updateNetwork();
		if (m_state == State::InGame) {
			updateMovement();
			runScript();
		}
		render();
		takeScreenshotIfDue();
	}
	if (m_network) {
		if (m_state == State::InGame) {
			m_network->send(message(ClientOp::Logout));
		}
		m_network->disconnect();
	}
	saveClientSettings();
	return 0;
}

// (Re)creates the window: fullscreen on the desktop resolution (debug only), or windowed. A windowed window
// can be resized and maximized only with the "Resizable window" setting; it keeps its size when recreated,
// a fixed window always has the default size.
void GameClient::createWindow()
{
	m_windowDirty = false;
	const bool wasWindowed = m_window.isOpen() && !m_windowFullscreen;
	const sf::Vector2u previousSize =
	    m_window.isOpen() ? m_window.getSize() : sf::Vector2u{WINDOW_WIDTH, WINDOW_HEIGHT};
	m_windowFullscreen = debugMode() && m_settings.fullscreen;
	m_windowResizable = m_settings.resizableWindow;
	const std::string title =
	    m_characterName.empty() || m_state != State::InGame ? "Game2D" : "Game2D - " + m_characterName;
	if (m_windowFullscreen) {
		m_window.create(sf::VideoMode::getDesktopMode(), title, sf::State::Fullscreen);
	} else if (m_windowResizable) {
		const sf::Vector2u size = wasWindowed ? previousSize : sf::Vector2u{WINDOW_WIDTH, WINDOW_HEIGHT};
		m_window.create(sf::VideoMode(size), title, sf::Style::Default);
	} else {
		m_window.create(sf::VideoMode({WINDOW_WIDTH, WINDOW_HEIGHT}), title, sf::Style::Titlebar | sf::Style::Close);
	}
	if (m_windowResizable && !m_windowFullscreen) {
		m_window.setMinimumSize(sf::Vector2u{MIN_WINDOW_WIDTH, MIN_WINDOW_HEIGHT});
	}
	m_window.setVerticalSyncEnabled(m_settings.vsync);
	m_window.setFramerateLimit(m_settings.vsync ? 0 : unsigned(m_settings.fpsLimit));
	m_window.setKeyRepeatEnabled(true);
	m_gui.setViewSize(sf::Vector2f(m_window.getSize()));
}

// --screenshot: saves the window, then exits. With --autologin a moment after entering the world (and after
// the --script ran), otherwise shortly after start (login screen).
void GameClient::takeScreenshotIfDue()
{
	if (m_options.screenshot.empty()) {
		return;
	}
	if (m_options.autoLogin && (m_state != State::InGame || m_enteredAt == ClientClock::time_point{})) {
		return;
	}
	const auto since = m_options.autoLogin ? m_enteredAt : m_startTime;
	const auto due = std::chrono::milliseconds(m_options.autoLogin ? 2500 + 400 * int(m_options.script.size()) : 1500);
	if (ClientClock::now() - since <= due) {
		return;
	}
	sf::Texture texture(m_window.getSize());
	texture.update(m_window);
	if (texture.copyToImage().saveToFile(m_options.screenshot)) {
		log::info("Screenshot saved to {}", m_options.screenshot);
	}
	m_window.close();
}

// ------------------------------------------------------------------ network

void GameClient::startLogin()
{
	if (m_state != State::Login) {
		return;
	}
	m_options.login = m_login->loginName();
	m_options.password = m_login->password();
	if (m_options.login.empty() || m_options.password.empty()) {
		setStatus("Enter login and password.");
		return;
	}
	m_network.reset();
	m_world = std::make_unique<ClientWorld>(m_types, m_assets);
	m_network = std::make_unique<NetClient>();
	m_network->connect(m_options.host, m_options.port);
	m_state = State::Connecting;
	setStatus("Connecting to " + m_options.host + ":" + std::to_string(m_options.port) + "...");
}

void GameClient::updateNetwork()
{
	if (!m_network) {
		return;
	}
	NetClient::Event event;
	while (m_network && m_network->poll(event)) {
		switch (event.type) {
			case NetClient::Event::Type::Connected:
				onConnected();
				break;
			case NetClient::Event::Type::Message:
				handleMessage(event.data);
				break;
			case NetClient::Event::Type::Disconnected:
				onDisconnected(event.reason);
				return;
		}
	}
	sendPingIfDue();
}

void GameClient::onConnected()
{
	auto outgoingMessage = message(ClientOp::LoginRequest);
	outgoingMessage.add<uint16_t>(PROTOCOL_VERSION);
	outgoingMessage.addString(m_options.login);
	outgoingMessage.addString(m_options.password);
	m_network->send(std::move(outgoingMessage));
	m_state = State::Authenticating;
	setStatus("Logging in...");
}

void GameClient::onDisconnected(const std::string& reason)
{
	// keep a login error from the server (e.g. wrong password); otherwise show why the connection ended
	if (m_state != State::Login || m_status.empty()) {
		setStatus("Disconnected: " + reason);
	}
	m_state = State::Login;
	m_world = std::make_unique<ClientWorld>(m_types, m_assets);
	m_network->disconnect();
	m_network.reset();
}

void GameClient::sendPingIfDue()
{
	const auto now = ClientClock::now();
	if (m_network && m_state == State::InGame && now - m_lastPing > std::chrono::seconds(15)) {
		m_lastPing = now;
		m_network->send(message(ClientOp::Ping));
	}
}

void GameClient::handleMessage(std::vector<uint8_t>& messageBytes)
{
	try {
		NetworkMessage incomingMessage(messageBytes);
		const auto operation = static_cast<ServerOp>(incomingMessage.getOpcode());
		switch (operation) {
			case ServerOp::LoginResponse:
				onLoginResponse(incomingMessage);
				break;
			case ServerOp::CharacterData:
				incomingMessage.getString(64);
				incomingMessage.get<uint16_t>();
				break;
			case ServerOp::EnterWorldResponse:
				onEnterWorldResponse(incomingMessage);
				break;
			case ServerOp::Disconnect:
				setStatus(incomingMessage.getString());
				break;
			case ServerOp::Pong:
				break;
			default:
				if (!m_world->handle(operation, incomingMessage)) {
					log::warn("Unknown opcode {:02x}", int(operation));
				}
				break;
		}
	} catch (const ProtocolError& exception) {
		log::error("Protocol error: {}", exception.what());
		setStatus(std::string("Protocol error: ") + exception.what());
		m_network->disconnect();
	}
}

void GameClient::onLoginResponse(NetworkMessage& incomingMessage)
{
	const bool ok = incomingMessage.getByte() != 0;
	std::string text = incomingMessage.getString();
	m_characterName = incomingMessage.getString(64);
	const uint32_t hash = incomingMessage.get<uint32_t>();
	if (!ok) {
		setStatus(text);
		m_state = State::Login;
		return;
	}
	if (hash != m_types.hash()) {
		log::warn("items.json differs from server ({:08x} vs {:08x})", m_types.hash(), hash);
	}
	setStatus("Welcome, " + m_characterName + ". Entering world...");
	m_network->send(message(ClientOp::EnterWorldRequest));
	m_state = State::EnteringWorld;
}

void GameClient::onEnterWorldResponse(NetworkMessage& incomingMessage)
{
	const bool ok = incomingMessage.getByte() != 0;
	std::string text = incomingMessage.getString();
	const uint32_t id = incomingMessage.get<uint32_t>();
	m_world->mapId = incomingMessage.getString(64);
	m_world->mapName = incomingMessage.getString(128);
	if (!ok) {
		setStatus(text);
		return;
	}
	m_world->selfId = id;
	m_state = State::InGame;
	m_enteredAt = ClientClock::now();
	m_gui.setFocus(nullptr);
	m_window.setTitle("Game2D - " + m_characterName);
	log::info("Entered world as {} (id {}) on {}", m_characterName, id, m_world->mapId);
}

} // namespace g2d
