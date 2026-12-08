#pragma once
#include <SFML/Graphics.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include "ClientSettings.h"
#include "ClientWorld.h"
#include "Gui/Gui.h"
#include "ui/Hud.h"
#include "ui/LoginScreen.h"
#include "NetClient.h"
#include "Render/SpriteAtlas.h"

namespace g2d {

struct ClientOptions {
    std::string host = "127.0.0.1";
    uint16_t port = 7171;
    std::string login;
    std::string password;
    bool autoLogin = false;
    std::string screenshot;  // save a PNG ~2s after entering the world, then exit (automated checks)
    std::string script;      // optional walk keys for automated checks, e.g. "ddddwwF3"
    bool debug = false;      // --debug: unlocks the debug options (fullscreen, zoom, F2/F3) for this run
    std::filesystem::path root;
};

// Collects quads for one texture and flushes when the texture changes, so items and creatures
// can be interleaved tile by tile (correct overlap for tall sprites) with few draw calls.
class RenderBatch {
public:
    explicit RenderBatch(sf::RenderTarget& target) : target_(target) {}
    sf::VertexArray& use(const sf::Texture* texture);
    void flush();

private:
    sf::RenderTarget& target_;
    const sf::Texture* texture_ = nullptr;
    sf::VertexArray vertices_{sf::PrimitiveType::Triangles};
};

class GameClient {
public:
    explicit GameClient(ClientOptions opts);
    int run();

private:
    enum class State { Login, Connecting, Authenticating, EnteringWorld, InGame };
    using TileList = std::vector<std::pair<Position, const NetTile*>>;
    using CreatureList = std::vector<const ClientCreature*>;

    // Values shared by all draw calls of one frame.
    struct FrameContext {
        ClientClock::time_point now;
        int64_t timeMs = 0;
        int viewerZ = 0;
        sf::Vector2f viewerOffset;  // floor-adjusted coordinates -> viewer floor coordinates
        int firstFloor = 0;         // highest visible floor (smallest z)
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
    void handleMessage(std::vector<uint8_t>& msg);
    void onLoginResponse(NetworkMessage& r);
    void onEnterWorldResponse(NetworkMessage& r);
    void setStatus(std::string s) { status_ = std::move(s); }

    // --- input (GameClientInput.cpp)
    void handleEvent(const sf::Event& e);
    void handleLoginInput(const sf::Event& e);
    void handleGameInput(const sf::Event& e);
    bool handleMouse(const sf::Event& e);
    void handleGameKey(sf::Keyboard::Key key);
    bool handleDebugKey(sf::Keyboard::Key key);
    void sendChat(const std::string& text);
    void changeZoom(float delta);
    void logout();
    void useInFront();
    void useAt(sf::Vector2i pixel);
    void updateMovement();
    std::optional<Direction> pressedDirection() const;
    void sendWalk(Direction d, bool turnOnly);
    void runScript();
    const ClientCreature* creatureAt(sf::Vector2i pixel) const;
    void attack(uint32_t creatureId);
    void targetNearest();

    // --- world rendering (GameClientRender.cpp)
    void render();
    void renderWorld();
    FrameContext makeFrameContext() const;
    void setupCamera(const FrameContext& f);
    std::vector<TileList> tilesByFloor() const;
    void drawFloor(int z, const TileList& tiles, const FrameContext& f, RenderBatch& batch);
    void drawGroundLayer(const TileList& tiles, float offset, sf::Color tint, const FrameContext& f, RenderBatch& batch);
    void drawObjectLayer(const TileList& tiles, std::unordered_map<uint64_t, CreatureList>& creatures, float offset, sf::Color tint,
                         const FrameContext& f, RenderBatch& batch);
    int drawTileObjects(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& f, RenderBatch& batch);
    void drawTopItems(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& f, RenderBatch& batch);
    void drawCreatures(CreatureList list, int elevation, sf::Color tint, const FrameContext& f, RenderBatch& batch);
    void drawEffects(int z, float offset, const FrameContext& f, RenderBatch& batch);
    std::unordered_map<uint64_t, CreatureList> creaturesByTile(int z);
    void drawCollisionOverlay();
    sf::Color collisionColor(const Position& p);
    void drawCreatureOverlays(const FrameContext& f);
    void drawCreatureOverlay(const ClientCreature& c, const FrameContext& f);
    float fitZoom() const;  // zoom that shows the whole visible area in the window
    sf::FloatRect gameArea() const;
    sf::FloatRect computeGameFrame() const;
    bool inGameFrame(sf::Vector2i pixel) const;
    sf::View frameScreenView() const;
    void drawGameFrameBorder();
    void drawTargetFrame(sf::Vector2i corner);
    void drawHealthBar(sf::Vector2i top, float health);
    void drawAnimatedTexts(const FrameContext& f);
    sf::Vector2f creatureDrawPos(const ClientCreature& c, ClientClock::time_point now) const;  // floor-adjusted tile units

    // --- GUI and settings (GameClientHud.cpp)
    void buildUi();
    void connectLogin();
    void connectHud();
    void syncUi(bool inGame);
    void syncLogin();
    void syncHud();
    std::string infoText() const;
    std::string helpText() const;
    void focusChat();
    void toggleSettings();
    bool closeSettings();  // true when the settings window was open
    bool debugMode() const { return opts_.debug || settings_.debug; }
    void loadClientSettings();
    void saveClientSettings();
    void setSettings(const ClientSettings& settings);
    void setDebugOptions(const DebugOptions& debug);
    void applySettings();
    void applyTheme();
    void drawStackInspector();
    void drawText(const std::string& s, sf::Vector2f pos, unsigned size, sf::Color color = sf::Color::White, bool centered = false);

    ClientOptions opts_;
    sf::RenderWindow window_;
    sf::View worldView_;
    sf::FloatRect gameFrame_;  // window pixels showing the map: fixed VISIBLE_W:VISIBLE_H ratio, rest covered
    sf::Font font_;
    bool hasFont_ = false;
    ItemTypes types_;
    SpriteAtlas atlas_;
    std::unique_ptr<NetClient> net_;
    std::unique_ptr<ClientWorld> world_;
    State state_ = State::Login;
    std::string status_;
    std::string characterName_;
    gui::Gui gui_;
    ui::LoginScreen* login_ = nullptr;  // owned by gui_
    ui::Hud* hud_ = nullptr;
    sf::Clock uiClock_;
    ClientSettings settings_;
    ClientSettings savedSettings_;  // what is in the settings file
    DebugOptions debug_;
    bool windowFullscreen_ = false;
    bool windowDirty_ = false;  // recreate the window after the current events (fullscreen switch)
    float viewZoom_ = 2.f;      // zoom used for the current frame
    ClientClock::time_point lastPing_{};
    ClientClock::time_point start_ = ClientClock::now();
    sf::Clock fpsClock_;
    int frames_ = 0;
    float fps_ = 0.f;
    ClientClock::time_point enteredAt_{};
    size_t scriptPos_ = 0;
    ClientClock::time_point nextScriptAt_{};
};

// Shared rendering constants.
constexpr int TILE_PX = 32;
constexpr float CREATURE_OFFSET = 8.f;  // creatures stand displaced up-left (oblique projection)

}  // namespace g2d
