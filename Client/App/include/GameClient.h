#pragma once
#include "Sprite/AnimationTimers.h"
#include "ClientSettings.h"
#include "ClientWorld.h"
#include "Gui/Gui.h"
#include "InputBindings.h"
#include "NetClient.h"
#include "Render/SpriteAtlas.h"
#include "ui/Hud.h"
#include "ui/LoginScreen.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace g2d {

struct ClientOptions
{
	std::string host = "127.0.0.1";
	uint16_t port = 7171;
	std::string login;
	std::string password;
	bool autoLogin = false;
	std::string screenshot; // save a PNG ~2s after entering the world, then exit (automated checks)
	std::string script;     // optional walk keys for automated checks, e.g. "ddddwwF3"
	bool debug = false;     // --debug: unlocks the debug options (fullscreen, zoom, F2/F3) for this run
	std::filesystem::path root;
};

// Collects quads for one texture and flushes when the texture changes, so items and creatures
// can be interleaved tile by tile (correct overlap for tall sprites) with few draw calls.
class RenderBatch
{
public:
	explicit RenderBatch(sf::RenderTarget& target) : m_target(target) {}
	sf::VertexArray& use(const sf::Texture* texture);
	void flush();

private:
	sf::RenderTarget& m_target;
	const sf::Texture* m_texture = nullptr;
	sf::VertexArray m_vertices{sf::PrimitiveType::Triangles};
};

class GameClient
{
public:
	explicit GameClient(ClientOptions options);
	int run();

private:
	enum class State
	{
		Login,
		Connecting,
		Authenticating,
		EnteringWorld,
		InGame
	};
	using TileList = std::vector<std::pair<Position, const NetTile*>>;
	using CreatureList = std::vector<const ClientCreature*>;

	// An item the player drags out of the world with the left button (to the inventory or another tile).
	struct WorldItemDrag
	{
		Position from;
		uint16_t itemId = 0;
		uint16_t count = 1;
		sf::Vector2i pressPixel;
		bool active = false; // the mouse moved far enough to be a drag
	};

	// Values shared by all draw calls of one frame.
	struct FrameContext
	{
		ClientClock::time_point now;
		int64_t timeMilliseconds = 0;
		int viewerZ = 0;
		sf::Vector2f viewerOffset; // floor-adjusted coordinates -> viewer floor coordinates
		int firstFloor = 0;        // highest visible floor (smallest z)
		int deepestFloor = 0;
	};

	// --- startup / main loop (GameClient.cpp)
	bool loadAssets(std::string& error);
	void loadFont();
	void createWindow();
	void takeScreenshotIfDue();

	// --- network (GameClient.cpp)
	void startLogin();
	void updateNetwork();
	void onConnected();
	void onDisconnected(const std::string& reason);
	void sendPingIfDue();
	void handleMessage(std::vector<uint8_t>& messageBytes);
	void onLoginResponse(NetworkMessage& incomingMessage);
	void onEnterWorldResponse(NetworkMessage& incomingMessage);
	void setStatus(std::string status) { m_status = std::move(status); }

	// --- input (GameClientInput.cpp)
	void handleEvent(const sf::Event& event);
	void handleLoginInput(const sf::Event& event);
	void handleGameInput(const sf::Event& event);
	bool handleMouse(const sf::Event& event);
	void handleGameKey(sf::Keyboard::Key key);
	void handleDebugAction(InputAction action);
	void useOrAttackAt(sf::Vector2i pixel);
	Position tileAt(sf::Vector2i pixel) const; // tile under a window pixel on the player's floor
	void beginWorldDrag(sf::Vector2i pixel);
	void updateWorldDrag(sf::Vector2i pixel);
	void finishWorldDrag(sf::Vector2i pixel);
	void sendMoveItem(const ItemLocation& from, const ItemLocation& to, uint16_t count);
	void useItem(const ItemLocation& location); // an inventory or equipment item
	void sendChat(const std::string& text);
	void changeZoom(float delta);
	void logout();
	void useInFront();
	void useAt(sf::Vector2i pixel);
	void updateMovement();
	void sendWalk(Direction direction, bool turnOnly);
	void runScript();
	const ClientCreature* creatureAt(sf::Vector2i pixel) const;
	void attack(uint32_t creatureId);
	void targetNearest();

	// --- world rendering (GameClientRender.cpp)
	void render();
	void renderWorld();
	FrameContext makeFrameContext() const;
	// World units per sheet pixel (sprites are drawn TILE_PIXELS per tile, whatever the sheets' tile size).
	float spriteScale() const;
	void setupCamera(const FrameContext& frameContext);
	std::vector<TileList> tilesByFloor() const;
	void drawFloor(int z, const TileList& tiles, const FrameContext& frameContext, RenderBatch& batch);
	void drawGroundLayer(const TileList& tiles, float offset, sf::Color tint, const FrameContext& frameContext,
	                     RenderBatch& batch);
	void drawObjectLayer(const TileList& tiles, std::unordered_map<uint64_t, CreatureList>& creatures, float offset,
	                     sf::Color tint, const FrameContext& frameContext, RenderBatch& batch);
	int drawTileObjects(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& frameContext,
	                    RenderBatch& batch);
	void drawTopItems(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& frameContext,
	                  RenderBatch& batch);
	void drawCreatures(CreatureList list, int elevation, sf::Color tint, const FrameContext& frameContext,
	                   RenderBatch& batch);
	void drawEffects(int z, float offset, const FrameContext& frameContext, RenderBatch& batch);
	void drawMissiles(int z, float offset, const FrameContext& frameContext, RenderBatch& batch);
	std::unordered_map<uint64_t, CreatureList> creaturesByTile(int z, ClientClock::time_point now);
	void drawCollisionOverlay();
	sf::Color collisionColor(const Position& position);
	void drawCreatureOverlays(const FrameContext& frameContext);
	void drawCreatureOverlay(const ClientCreature& creature, const FrameContext& frameContext);
	float fitZoom() const; // zoom that shows the whole visible area in the game area
	sf::FloatRect gameArea() const;
	sf::FloatRect computeGameFrame() const;
	bool inGameFrame(sf::Vector2i pixel) const;
	sf::View frameScreenView() const;
	void drawGameFrameBorder();
	void drawTargetFrame(sf::Vector2i corner, sf::Vector2f size);
	void drawHealthBar(sf::Vector2i top, float health);
	void drawAnimatedTexts(const FrameContext& frameContext);
	sf::Vector2f creatureDrawPosition(const ClientCreature& creature,
	                                  ClientClock::time_point now) const; // floor-adjusted tile units

	// --- GUI and settings (GameClientHud.cpp)
	void buildUi();
	void connectLogin();
	void connectHud();
	void connectInventory();
	void drawItemIcon(sf::RenderTarget& target, uint32_t itemId, sf::FloatRect bounds) const;
	void syncUi(bool inGame);
	void syncLogin();
	void syncHud();
	std::string infoText() const;
	std::string helpText() const;
	void focusChat();
	void toggleSettings();
	bool closeSettings(); // true when the settings window was open
	bool debugMode() const { return m_options.debug || m_settings.debug; }
	void loadClientSettings();
	void saveClientSettings();
	void setSettings(const ClientSettings& settings);
	void setDebugOptions(const DebugOptions& debug);
	void applySettings();
	void applyTheme();
	void drawStackInspector();
	void drawText(const std::string& text, sf::Vector2f position, unsigned size, sf::Color color = sf::Color::White,
	              bool centered = false);

	ClientOptions m_options;
	sf::RenderWindow m_window;
	sf::View m_worldView;
	sf::FloatRect m_gameFrame; // window pixels showing the map: fixed VISIBLE_W:VISIBLE_H ratio, rest covered
	sf::Font m_font;
	bool m_hasFont = false;
	Assets m_assets;                          // every asset definition (Data/assets.json and the files it lists)
	const ItemTypes& m_types = m_assets.items; // shorthand for the item definitions
	SpriteAtlas m_atlas;
	AnimationTimers m_animationTimers; // one timer per animation group, advanced once per rendered frame
	std::unique_ptr<NetClient> m_network;
	std::unique_ptr<ClientWorld> m_world;
	State m_state = State::Login;
	std::string m_status;
	std::string m_characterName;
	gui::Gui m_gui;
	ui::LoginScreen* m_login = nullptr; // owned by m_gui
	ui::Hud* m_hud = nullptr;
	gui::ItemSlot::IconDrawer m_itemIconDrawer;
	std::optional<WorldItemDrag> m_worldDrag;
	sf::Clock m_uiClock;
	ClientSettings m_settings;
	ClientSettings m_savedSettings; // what is in the settings file
	DebugOptions m_debug;
	bool m_windowFullscreen = false;
	bool m_windowResizable = false;
	bool m_windowDirty = false; // recreate the window after the current events (fullscreen switch)
	float m_viewZoom = 2.f;     // zoom used for the current frame
	ClientClock::time_point m_lastPing{};
	ClientClock::time_point m_startTime = ClientClock::now();
	sf::Clock m_fpsClock;
	int m_frames = 0;
	float m_framesPerSecond = 0.f;
	ClientClock::time_point m_enteredAt{};
	size_t m_scriptPosition = 0;
	ClientClock::time_point m_nextScriptAt{};
};

// Shared rendering constants.
constexpr int TILE_PIXELS = 32;
constexpr float CREATURE_OFFSET = 8.f; // creatures stand displaced up-left (oblique projection)

} // namespace g2d
