// GUI of the game client: wiring of the UI components (Client/src/ui), client settings, the F2 tile
// inspector and plain text drawing for world overlays.
#include "Core/Log.h"
#include "GameClient.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace g2d {

namespace {

const gui::Theme DEFAULT_THEME;

uint8_t alphaFor(int opacityPercent, uint8_t base)
{
	return uint8_t(std::clamp(opacityPercent, 0, 100) * int(base) / 100);
}

} // namespace

void GameClient::drawText(const std::string& text, sf::Vector2f position, unsigned size, sf::Color color, bool centered)
{
	if (!m_hasFont) {
		return;
	}
	sf::Text drawable(m_font, text, size);
	drawable.setFillColor(color);
	drawable.setOutlineColor(sf::Color::Black);
	drawable.setOutlineThickness(1.5f);
	if (centered) {
		const auto bounds = drawable.getLocalBounds();
		position.x -= bounds.size.x / 2.f + bounds.position.x;
	}
	drawable.setPosition({std::round(position.x), std::round(position.y)});
	m_window.draw(drawable);
}

// ------------------------------------------------------------------ building

void GameClient::buildUi()
{
	m_gui.setFont(m_hasFont ? &m_font : nullptr);
	m_login = &m_gui.root().add<ui::LoginScreen>();
	m_hud = &m_gui.root().add<ui::Hud>();
	m_hud->setVisible(false);
	connectLogin();
	connectHud();
	applyTheme();
}

void GameClient::connectLogin()
{
	m_login->setCredentials(m_options.login, m_options.password);
	m_login->onLogin = [this] { startLogin(); };
	m_login->focusInput();
}

void GameClient::connectHud()
{
	m_hud->chat().onSend = [this](const std::string& text) { sendChat(text); };
	m_hud->chat().setPinned(m_settings.chatPinned);
	m_hud->chat().onPinChanged = [this](bool pinned) {
		ClientSettings settings = m_settings;
		settings.chatPinned = pinned;
		setSettings(settings);
		saveClientSettings();
	};
	m_hud->menu().onInventory = [this] { m_hud->inventory().toggle(); };
	m_hud->menu().onSettings = [this] { toggleSettings(); };
	m_hud->menu().onLogout = [this] { logout(); };
	ui::SettingsWindow& settings = m_hud->settings();
	settings.onSettingsChanged = [this](const ClientSettings& changed) { setSettings(changed); };
	settings.onDebugChanged = [this](const DebugOptions& debugOptions) { setDebugOptions(debugOptions); };
	settings.onClose = [this] { saveClientSettings(); };
	connectInventory();
}

// Inventory and equipment slots: drag between slots, drop into the world (on the tile under the cursor), right click
// uses.
void GameClient::connectInventory()
{
	m_itemIconDrawer = [this](sf::RenderTarget& target, uint32_t itemId, sf::FloatRect bounds) {
		drawItemIcon(target, itemId, bounds);
	};
	ui::InventoryWindow& inventory = m_hud->inventory();
	inventory.setIconDrawer(m_itemIconDrawer);
	inventory.onMoveItem = [this](const ItemLocation& from, const ItemLocation& to, uint16_t count) {
		sendMoveItem(from, to, count);
	};
	inventory.onDropOutside = [this](const ItemLocation& from, sf::Vector2f pixel, uint16_t count) {
		if (!inGameFrame(sf::Vector2i(pixel))) {
			return; // dropped on the covered area or the side panel: cancelled
		}
		sendMoveItem(from, ItemLocation::world(tileAt(sf::Vector2i(pixel))), count);
	};
	inventory.onUse = [this](const ItemLocation& location) { useItem(location); };
}

// The item's sprite (its first frame), scaled to fit `bounds` with the aspect ratio kept.
void GameClient::drawItemIcon(sf::RenderTarget& target, uint32_t itemId, sf::FloatRect bounds) const
{
	const ItemType* type = itemId <= UINT16_MAX ? m_types.get(uint16_t(itemId)) : nullptr;
	const sf::Texture* sheet = type ? m_atlas.sheet(type->sprite.sheet) : nullptr;
	if (!type || !sheet) {
		return;
	}
	const sf::IntRect source = SpriteAtlas::frameRect(type->sprite);
	if (source.size.x <= 0 || source.size.y <= 0) {
		return;
	}
	const float scale = std::min(bounds.size.x / float(source.size.x), bounds.size.y / float(source.size.y));
	const sf::Vector2f size(float(source.size.x) * scale, float(source.size.y) * scale);
	sf::VertexArray vertices(sf::PrimitiveType::Triangles);
	SpriteAtlas::appendQuad(vertices, sf::FloatRect(bounds.position + (bounds.size - size) / 2.f, size), source,
	                        sf::Color::White);
	target.draw(vertices, sf::RenderStates(sheet));
}

// ------------------------------------------------------------------ per-frame state

void GameClient::syncUi(bool inGame)
{
	m_gui.update(m_uiClock.restart().asSeconds());
	m_login->setVisible(!inGame);
	m_hud->setVisible(inGame);
	if (inGame) {
		syncHud();
	} else {
		syncLogin();
	}
}

void GameClient::syncLogin()
{
	const bool editable = m_state == State::Login;
	m_login->setEditable(editable);
	m_login->setStatus(m_status);
	m_login->setServer("Server " + m_options.host + ":" + std::to_string(m_options.port));
	if (editable && !m_gui.focused()) {
		m_login->focusInput();
	}
}

void GameClient::syncHud()
{
	m_hud->info().setInfo(infoText());
	m_hud->info().setHelp(helpText());
	m_hud->status().update(m_world->stats);
	m_hud->chat().sync(*m_world);
	m_hud->inventory().sync(*m_world);
}

std::string GameClient::infoText() const
{
	const std::string fps = m_settings.showFps ? std::format("   {:.0f} fps", m_framesPerSecond) : "";
	if (!debugMode()) {
		return m_world->mapName + fps;
	}
	const Position worldCenter = m_world->center;
	const size_t kilobytes = m_network ? m_network->bytesReceived() / 1024 : 0;
	return std::format("{}  {}  pos {},{},{}   zoom x{:.2f}{}   tiles {}  slices {}  rx {} KB", m_world->mapName,
	                   m_characterName, worldCenter.x, worldCenter.y, worldCenter.z, m_viewZoom, fps,
	                   m_world->tiles().size(), m_world->slicesReceived, kilobytes);
}

std::string GameClient::helpText() const
{
	std::string help =
	    "RMB use/attack  LMB drag items (Shift half, Ctrl one)  Space target  E use  I inventory  Enter chat  "
	    "F10 settings  Esc stop/logout";
	if (debugMode()) {
		help += "   [debug] wheel/+/- zoom  F2 stack  F3 collision  F11 fullscreen";
	}
	return help;
}

void GameClient::focusChat() { m_hud->chat().focusInput(); }

// ------------------------------------------------------------------ settings window

void GameClient::toggleSettings()
{
	if (closeSettings()) {
		return;
	}
	m_hud->settings().open(m_settings, m_debug, debugMode());
}

bool GameClient::closeSettings()
{
	ui::SettingsWindow& window = m_hud->settings();
	if (!window.isVisibleSelf()) {
		return false;
	}
	window.setVisible(false);
	saveClientSettings();
	return true;
}

// ------------------------------------------------------------------ settings

void GameClient::loadClientSettings()
{
	std::string error;
	if (!loadSettings(m_options.root / "Data" / "client_settings.json", m_settings, error)) {
		log::warn("Settings: {} (using defaults)", error);
	}
	m_savedSettings = m_settings;
}

void GameClient::saveClientSettings()
{
	if (m_settings == m_savedSettings) {
		return;
	}
	std::string error;
	if (saveSettings(m_options.root / "Data" / "client_settings.json", m_settings, error)) {
		m_savedSettings = m_settings;
	} else {
		log::warn("Settings: {}", error);
	}
}

void GameClient::setSettings(const ClientSettings& settings)
{
	m_settings = settings;
	m_settings.clamp();
	applySettings();
}

void GameClient::setDebugOptions(const DebugOptions& debug)
{
	m_debug = debug;
	if (m_hud->settings().isVisibleSelf()) {
		m_hud->settings().refresh(m_settings, m_debug, debugMode());
	}
}

// Applies everything that does not need a new window; a fullscreen switch is done after the event loop.
void GameClient::applySettings()
{
	applyTheme();
	m_window.setVerticalSyncEnabled(m_settings.vsync);
	m_window.setFramerateLimit(m_settings.vsync ? 0 : unsigned(m_settings.fpsLimit));
	const bool fullscreen = debugMode() && m_settings.fullscreen;
	if (fullscreen != m_windowFullscreen || m_settings.resizableWindow != m_windowResizable) {
		m_windowDirty = true;
	}
	if (m_hud) {
		m_hud->chat().setPinned(m_settings.chatPinned);
	}
}

void GameClient::applyTheme()
{
	gui::Theme& theme = m_gui.theme();
	theme.textSize = unsigned(m_settings.fontSize);
	theme.panel.a = alphaFor(m_settings.windowOpacity, DEFAULT_THEME.panel.a);
	theme.titleBar.a = alphaFor(m_settings.windowOpacity, 255);
	theme.input.a = alphaFor(m_settings.windowOpacity, 255);
	m_gui.setScale(m_settings.hudScale);
}

// ------------------------------------------------------------------ F2 tile inspector

// Item stack of the tile under the mouse, in render order.
void GameClient::drawStackInspector()
{
	m_window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(m_window.getSize()))));
	const sf::Vector2i mouse = sf::Mouse::getPosition(m_window);
	const sf::Vector2f worldPoint = m_window.mapPixelToCoords(mouse, m_worldView);
	if (!inGameFrame(mouse) || worldPoint.x < 0 || worldPoint.y < 0) {
		return;
	}
	const Position position = tileAt(sf::Mouse::getPosition(m_window));
	const float x = float(m_window.getSize().x) - 330.f;
	float y = 130.f * m_settings.hudScale;
	drawText(std::format("Tile {},{},{}  (render order bottom -> top)", position.x, position.y, position.z), {x, y}, 14,
	         sf::Color(255, 220, 150));
	y += 18.f;
	if (const NetTile* tile = m_world->tile(position)) {
		for (size_t i = 0; i < tile->items.size(); ++i) {
			const NetItem& item = tile->items[i];
			const ItemType* type = m_types.get(item.id);
			drawText(std::format("{}. [{}] {} #{}{}", i, type ? itemKindName(type->kind) : "?", type ? type->name : "?",
			                     item.id, (item.flags & NET_ITEM_TRANSITION) ? " (transition)" : ""),
			         {x, y}, 13);
			y += 16.f;
		}
	}
	for (auto& [id, creature] : m_world->creatures()) {
		if (creature.position == position) {
			drawText("creature: " + creature.info.name, {x, y}, 13, sf::Color(150, 220, 255));
			y += 16.f;
		}
	}
}

} // namespace g2d
