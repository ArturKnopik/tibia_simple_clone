// Startup, main loop and network handling of the game client.
#include "GameClient.h"

#include <cmath>

#include "Core/Log.h"
#include "ui/HudWindows.h"

namespace g2d {

// Default window: the map at 2x plus the side panel (at the current HUD scale).
constexpr unsigned GAME_W = VISIBLE_W * TILE_PX * 2;
constexpr unsigned WINDOW_H = VISIBLE_H * TILE_PX * 2;

GameClient::GameClient(ClientOptions opts) : opts_(std::move(opts)) {}

bool GameClient::loadAssets(std::string& error) {
    const auto sprites = opts_.root / "Assets" / "Sprites";
    if (!types_.load(opts_.root / "Data" / "items.json", error) || !atlas_.load(types_, opts_.root, error)) {
        return false;
    }
    if (!atlas_.loadSheet("outfits", sprites / "outfits.png", error) || !atlas_.loadSheet("effects", sprites / "effects.png", error)) {
        return false;
    }
    loadFont();
    return true;
}

void GameClient::loadFont() {
    std::vector<std::filesystem::path> fonts;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(opts_.root / "Assets" / "Fonts", ec)) {
        if (e.path().extension() == ".ttf" || e.path().extension() == ".otf") {
            fonts.push_back(e.path());
        }
    }
    fonts.push_back("C:/Windows/Fonts/segoeui.ttf");
    fonts.push_back("C:/Windows/Fonts/arial.ttf");
    fonts.push_back("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
    for (auto& f : fonts) {
        if (std::filesystem::exists(f, ec) && font_.openFromFile(f)) {
            hasFont_ = true;
            return;
        }
    }
    log::warn("No font found (put a .ttf into Assets/Fonts); text will not be shown");
}

int GameClient::run() {
    std::string error;
    if (!loadAssets(error)) {
        log::error("Asset loading failed: {}", error);
        return 1;
    }
    loadClientSettings();
    createWindow();
    world_ = std::make_unique<ClientWorld>(types_);
    buildUi();
    if (opts_.autoLogin && !opts_.login.empty()) {
        startLogin();
    }
    while (window_.isOpen()) {
        while (const std::optional e = window_.pollEvent()) {
            handleEvent(*e);
        }
        if (windowDirty_) {
            createWindow();
        }
        updateNetwork();
        if (state_ == State::InGame) {
            updateMovement();
            runScript();
        }
        render();
        takeScreenshotIfDue();
    }
    if (net_) {
        if (state_ == State::InGame) {
            net_->send(message(ClientOp::Logout));
        }
        net_->disconnect();
    }
    saveClientSettings();
    return 0;
}

// (Re)creates the window: windowed with the default size, or fullscreen on the desktop resolution (debug only).
void GameClient::createWindow() {
    windowDirty_ = false;
    windowFullscreen_ = debugMode() && settings_.fullscreen;
    const std::string title = characterName_.empty() || state_ != State::InGame ? "Game2D" : "Game2D - " + characterName_;
    if (windowFullscreen_) {
        window_.create(sf::VideoMode::getDesktopMode(), title, sf::State::Fullscreen);
    } else {
        const unsigned panel = unsigned(std::lround(ui::SidePanel::WIDTH * settings_.hudScale));
        window_.create(sf::VideoMode({GAME_W + panel, WINDOW_H}), title);
    }
    window_.setVerticalSyncEnabled(settings_.vsync);
    window_.setFramerateLimit(settings_.vsync ? 0 : unsigned(settings_.fpsLimit));
    window_.setKeyRepeatEnabled(true);
    gui_.setViewSize(sf::Vector2f(window_.getSize()));
}

// --screenshot: saves the window, then exits. With --autologin a moment after entering the world (and after
// the --script ran), otherwise shortly after start (login screen).
void GameClient::takeScreenshotIfDue() {
    if (opts_.screenshot.empty()) {
        return;
    }
    if (opts_.autoLogin && (state_ != State::InGame || enteredAt_ == ClientClock::time_point{})) {
        return;
    }
    const auto since = opts_.autoLogin ? enteredAt_ : start_;
    const auto due = std::chrono::milliseconds(opts_.autoLogin ? 2500 + 400 * int(opts_.script.size()) : 1500);
    if (ClientClock::now() - since <= due) {
        return;
    }
    sf::Texture tex(window_.getSize());
    tex.update(window_);
    if (tex.copyToImage().saveToFile(opts_.screenshot)) {
        log::info("Screenshot saved to {}", opts_.screenshot);
    }
    window_.close();
}

// ------------------------------------------------------------------ network

void GameClient::startLogin() {
    if (state_ != State::Login) {
        return;
    }
    opts_.login = login_->loginName();
    opts_.password = login_->password();
    if (opts_.login.empty() || opts_.password.empty()) {
        setStatus("Enter login and password.");
        return;
    }
    net_.reset();
    world_ = std::make_unique<ClientWorld>(types_);
    net_ = std::make_unique<NetClient>();
    net_->connect(opts_.host, opts_.port);
    state_ = State::Connecting;
    setStatus("Connecting to " + opts_.host + ":" + std::to_string(opts_.port) + "...");
}

void GameClient::updateNetwork() {
    if (!net_) {
        return;
    }
    NetClient::Event ev;
    while (net_ && net_->poll(ev)) {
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

void GameClient::onConnected() {
    auto w = message(ClientOp::LoginRequest);
    w.add<uint16_t>(PROTOCOL_VERSION);
    w.addString(opts_.login);
    w.addString(opts_.password);
    net_->send(std::move(w));
    state_ = State::Authenticating;
    setStatus("Logging in...");
}

void GameClient::onDisconnected(const std::string& reason) {
    // keep a login error from the server (e.g. wrong password); otherwise show why the connection ended
    if (state_ != State::Login || status_.empty()) {
        setStatus("Disconnected: " + reason);
    }
    state_ = State::Login;
    world_ = std::make_unique<ClientWorld>(types_);
    net_->disconnect();
    net_.reset();
}

void GameClient::sendPingIfDue() {
    const auto now = ClientClock::now();
    if (net_ && state_ == State::InGame && now - lastPing_ > std::chrono::seconds(15)) {
        lastPing_ = now;
        net_->send(message(ClientOp::Ping));
    }
}

void GameClient::handleMessage(std::vector<uint8_t>& msg) {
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
                if (!world_->handle(op, r)) {
                    log::warn("Unknown opcode {:02x}", int(op));
                }
                break;
        }
    } catch (const ProtocolError& e) {
        log::error("Protocol error: {}", e.what());
        setStatus(std::string("Protocol error: ") + e.what());
        net_->disconnect();
    }
}

void GameClient::onLoginResponse(NetworkMessage& r) {
    const bool ok = r.getByte() != 0;
    std::string text = r.getString();
    characterName_ = r.getString(64);
    const uint32_t hash = r.get<uint32_t>();
    if (!ok) {
        setStatus(text);
        state_ = State::Login;
        return;
    }
    if (hash != types_.hash()) {
        log::warn("items.json differs from server ({:08x} vs {:08x})", types_.hash(), hash);
    }
    setStatus("Welcome, " + characterName_ + ". Entering world...");
    net_->send(message(ClientOp::EnterWorldRequest));
    state_ = State::EnteringWorld;
}

void GameClient::onEnterWorldResponse(NetworkMessage& r) {
    const bool ok = r.getByte() != 0;
    std::string text = r.getString();
    const uint32_t id = r.get<uint32_t>();
    world_->mapId = r.getString(64);
    world_->mapName = r.getString(128);
    if (!ok) {
        setStatus(text);
        return;
    }
    world_->selfId = id;
    state_ = State::InGame;
    enteredAt_ = ClientClock::now();
    gui_.setFocus(nullptr);
    window_.setTitle("Game2D - " + characterName_);
    log::info("Entered world as {} (id {}) on {}", characterName_, id, world_->mapId);
}

}  // namespace g2d
