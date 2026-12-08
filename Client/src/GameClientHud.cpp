// GUI of the game client: wiring of the UI components (Client/src/ui), client settings, the F2 tile
// inspector and plain text drawing for world overlays.
#include <algorithm>
#include <cmath>
#include <format>

#include "Core/Log.h"
#include "GameClient.h"

namespace g2d {

namespace {

const gui::Theme DEFAULT_THEME;

uint8_t alphaFor(int opacityPercent, uint8_t base) {
    return uint8_t(std::clamp(opacityPercent, 0, 100) * int(base) / 100);
}

}  // namespace

void GameClient::drawText(const std::string& s, sf::Vector2f pos, unsigned size, sf::Color color, bool centered) {
    if (!hasFont_) {
        return;
    }
    sf::Text t(font_, s, size);
    t.setFillColor(color);
    t.setOutlineColor(sf::Color::Black);
    t.setOutlineThickness(1.5f);
    if (centered) {
        const auto bounds = t.getLocalBounds();
        pos.x -= bounds.size.x / 2.f + bounds.position.x;
    }
    t.setPosition({std::round(pos.x), std::round(pos.y)});
    window_.draw(t);
}

// ------------------------------------------------------------------ building

void GameClient::buildUi() {
    gui_.setFont(hasFont_ ? &font_ : nullptr);
    login_ = &gui_.root().add<ui::LoginScreen>();
    hud_ = &gui_.root().add<ui::Hud>();
    hud_->setVisible(false);
    connectLogin();
    connectHud();
    applyTheme();
}

void GameClient::connectLogin() {
    login_->setCredentials(opts_.login, opts_.password);
    login_->onLogin = [this] { startLogin(); };
    login_->focusInput();
}

void GameClient::connectHud() {
    hud_->chat().onSend = [this](const std::string& text) { sendChat(text); };
    hud_->menu().onSettings = [this] { toggleSettings(); };
    hud_->menu().onLogout = [this] { logout(); };
    ui::SettingsWindow& settings = hud_->settings();
    settings.onSettingsChanged = [this](const ClientSettings& s) { setSettings(s); };
    settings.onDebugChanged = [this](const DebugOptions& d) { setDebugOptions(d); };
    settings.onClose = [this] { saveClientSettings(); };
}

// ------------------------------------------------------------------ per-frame state

void GameClient::syncUi(bool inGame) {
    gui_.update(uiClock_.restart().asSeconds());
    login_->setVisible(!inGame);
    hud_->setVisible(inGame);
    if (inGame) {
        syncHud();
    } else {
        syncLogin();
    }
}

void GameClient::syncLogin() {
    const bool editable = state_ == State::Login;
    login_->setEditable(editable);
    login_->setStatus(status_);
    login_->setServer("Server " + opts_.host + ":" + std::to_string(opts_.port));
    if (editable && !gui_.focused()) {
        login_->focusInput();
    }
}

void GameClient::syncHud() {
    hud_->info().setInfo(infoText());
    hud_->info().setHelp(helpText());
    hud_->status().update(world_->stats);
    hud_->chat().sync(*world_);
}

std::string GameClient::infoText() const {
    const std::string fps = settings_.showFps ? std::format("   {:.0f} fps", fps_) : "";
    if (!debugMode()) {
        return world_->mapName + fps;
    }
    const Position c = world_->center;
    const size_t kb = net_ ? net_->bytesReceived() / 1024 : 0;
    return std::format("{}  {}  pos {},{},{}   zoom x{:.2f}{}   tiles {}  slices {}  rx {} KB", world_->mapName, characterName_, c.x, c.y,
                       c.z, viewZoom_, fps, world_->tiles().size(), world_->slicesReceived, kb);
}

std::string GameClient::helpText() const {
    std::string help = "LMB/Space attack  E/RMB use  Enter chat  F10 settings  Esc stop/logout";
    if (debugMode()) {
        help += "   [debug] wheel/+/- zoom  F2 stack  F3 collision  F11 fullscreen";
    }
    return help;
}

void GameClient::focusChat() {
    hud_->chat().focusInput();
}

// ------------------------------------------------------------------ settings window

void GameClient::toggleSettings() {
    if (closeSettings()) {
        return;
    }
    hud_->settings().open(settings_, debug_, debugMode());
}

bool GameClient::closeSettings() {
    ui::SettingsWindow& window = hud_->settings();
    if (!window.isVisibleSelf()) {
        return false;
    }
    window.setVisible(false);
    saveClientSettings();
    return true;
}

// ------------------------------------------------------------------ settings

void GameClient::loadClientSettings() {
    std::string error;
    if (!loadSettings(opts_.root / "Data" / "client_settings.json", settings_, error)) {
        log::warn("Settings: {} (using defaults)", error);
    }
    savedSettings_ = settings_;
}

void GameClient::saveClientSettings() {
    if (settings_ == savedSettings_) {
        return;
    }
    std::string error;
    if (saveSettings(opts_.root / "Data" / "client_settings.json", settings_, error)) {
        savedSettings_ = settings_;
    } else {
        log::warn("Settings: {}", error);
    }
}

void GameClient::setSettings(const ClientSettings& settings) {
    settings_ = settings;
    settings_.clamp();
    applySettings();
}

void GameClient::setDebugOptions(const DebugOptions& debug) {
    debug_ = debug;
    if (hud_->settings().isVisibleSelf()) {
        hud_->settings().refresh(settings_, debug_, debugMode());
    }
}

// Applies everything that does not need a new window; a fullscreen switch is done after the event loop.
void GameClient::applySettings() {
    applyTheme();
    window_.setVerticalSyncEnabled(settings_.vsync);
    window_.setFramerateLimit(settings_.vsync ? 0 : unsigned(settings_.fpsLimit));
    const bool fullscreen = debugMode() && settings_.fullscreen;
    if (fullscreen != windowFullscreen_) {
        windowDirty_ = true;
    }
}

void GameClient::applyTheme() {
    gui::Theme& theme = gui_.theme();
    theme.textSize = unsigned(settings_.fontSize);
    theme.panel.a = alphaFor(settings_.windowOpacity, DEFAULT_THEME.panel.a);
    theme.titleBar.a = alphaFor(settings_.windowOpacity, 255);
    theme.input.a = alphaFor(settings_.windowOpacity, 255);
    gui_.setScale(settings_.hudScale);
}

// ------------------------------------------------------------------ F2 tile inspector

// Item stack of the tile under the mouse, in render order.
void GameClient::drawStackInspector() {
    window_.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window_.getSize()))));
    const sf::Vector2i mouse = sf::Mouse::getPosition(window_);
    const sf::Vector2f wp = window_.mapPixelToCoords(mouse, worldView_);
    if (!inGameFrame(mouse) || wp.x < 0 || wp.y < 0) {
        return;
    }
    const Position p{uint16_t(wp.x / TILE_PX), uint16_t(wp.y / TILE_PX), world_->center.z};
    const float x = float(window_.getSize().x) - 330.f;
    float y = 130.f * settings_.hudScale;
    drawText(std::format("Tile {},{},{}  (render order bottom -> top)", p.x, p.y, p.z), {x, y}, 14, sf::Color(255, 220, 150));
    y += 18.f;
    if (const NetTile* t = world_->tile(p)) {
        for (size_t i = 0; i < t->items.size(); ++i) {
            const NetItem& item = t->items[i];
            const ItemType* type = types_.get(item.id);
            drawText(std::format("{}. [{}] {} #{}{}", i, type ? itemKindName(type->kind) : "?", type ? type->name : "?", item.id,
                                 (item.flags & 1) ? " (transition)" : ""),
                     {x, y}, 13);
            y += 16.f;
        }
    }
    for (auto& [id, c] : world_->creatures()) {
        if (c.pos == p) {
            drawText("creature: " + c.info.name, {x, y}, 13, sf::Color(150, 220, 255));
            y += 16.f;
        }
    }
}

}  // namespace g2d
