// Startup, main loop and network handling of the game client.
#include "GameClient.h"

#include "Core/Log.h"
#include "ui/SidePanel.h"

namespace g2d {

// Default window: the map at 2x plus the side panel (at HUD scale 1).
constexpr unsigned WINDOW_W = VISIBLE_W * TILE_PX * 2 + unsigned(ui::SidePanel::WIDTH);
constexpr unsigned WINDOW_H = VISIBLE_H * TILE_PX * 2;
constexpr unsigned MIN_WINDOW_W = 480;
constexpr unsigned MIN_WINDOW_H = 360;

GameClient::GameClient(ClientOptions opts) : m_options(std::move(opts)) {}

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
	std::error_code ec;
	for (auto& e : std::filesystem::directory_iterator(m_options.root / "Assets" / "Fonts", ec)) {
		if (e.path().extension() == ".ttf" || e.path().extension() == ".otf") {
			fonts.push_back(e.path());
		}
	}
	fonts.push_back("C:/Windows/Fonts/segoeui.ttf");
	fonts.push_back("C:/Windows/Fonts/arial.ttf");
	fonts.push_back("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
	for (auto& f : fonts) {
		if (std::filesystem::exists(f, ec) && m_font.openFromFile(f)) {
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
		while (const std::optional e = m_window.pollEvent()) {
			handleEvent(*e);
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
	const sf::Vector2u previousSize = m_window.isOpen() ? m_window.getSize() : sf::Vector2u{WINDOW_W, WINDOW_H};
	m_windowFullscreen = debugMode() && m_settings.fullscreen;
	m_windowResizable = m_settings.resizableWindow;
	const std::string title =
	    m_characterName.empty() || m_state != State::InGame ? "Game2D" : "Game2D - " + m_characterName;
	if (m_windowFullscreen) {
		m_window.create(sf::VideoMode::getDesktopMode(), title, sf::State::Fullscreen);
	} else if (m_windowResizable) {
		const sf::Vector2u size = wasWindowed ? previousSize : sf::Vector2u{WINDOW_W, WINDOW_H};
		m_window.create(sf::VideoMode(size), title, sf::Style::Default);
	} else {
		m_window.create(sf::VideoMode({WINDOW_W, WINDOW_H}), title, sf::Style::Titlebar | sf::Style::Close);
	}
	if (m_windowResizable && !m_windowFullscreen) {
		m_window.setMinimumSize(sf::Vector2u{MIN_WINDOW_W, MIN_WINDOW_H});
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
	sf::Texture tex(m_window.getSize());
	tex.update(m_window);
	if (tex.copyToImage().saveToFile(m_options.screenshot)) {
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
	NetClient::Event ev;
	while (m_network && m_network->poll(ev)) {
		switch (ev.type) {
			case NetClient::Event::Type::Connected:
				onConnected();
				break;
			case NetClient::Event::Type::Message:
				handleMessage(ev.data);
				break;
			case NetClient::Event::Type::Disconnected:
				onDisconnected(ev.reason);
				return;
		}
	}
	sendPingIfDue();
}

void GameClient::onConnected()
{
	auto w = message(ClientOp::LoginRequest);
	w.add<uint16_t>(PROTOCOL_VERSION);
	w.addString(m_options.login);
	w.addString(m_options.password);
	m_network->send(std::move(w));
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

void GameClient::handleMessage(std::vector<uint8_t>& msg)
{
	try {
		NetworkMessage r(msg);
		const auto op = static_cast<ServerOp>(r.getOpcode());
		switch (op) {
			case ServerOp::LoginResponse:
				onLoginResponse(r);
				break;
			case ServerOp::CharacterData:
				r.getString(64);
				r.get<uint16_t>();
				break;
			case ServerOp::EnterWorldResponse:
				onEnterWorldResponse(r);
				break;
			case ServerOp::Disconnect:
				setStatus(r.getString());
				break;
			case ServerOp::Pong:
				break;
			default:
				if (!m_world->handle(op, r)) {
					log::warn("Unknown opcode {:02x}", int(op));
				}
				break;
		}
	} catch (const ProtocolError& e) {
		log::error("Protocol error: {}", e.what());
		setStatus(std::string("Protocol error: ") + e.what());
		m_network->disconnect();
	}
}

void GameClient::onLoginResponse(NetworkMessage& r)
{
	const bool ok = r.getByte() != 0;
	std::string text = r.getString();
	m_characterName = r.getString(64);
	const uint32_t hash = r.get<uint32_t>();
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

void GameClient::onEnterWorldResponse(NetworkMessage& r)
{
	const bool ok = r.getByte() != 0;
	std::string text = r.getString();
	const uint32_t id = r.get<uint32_t>();
	m_world->mapId = r.getString(64);
	m_world->mapName = r.getString(128);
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
