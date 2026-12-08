#pragma once
#include <SFML/Graphics.hpp>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "EditorDocument.h"
#include "Render/SpriteAtlas.h"

namespace g2d {

struct OverlayMesh;  // quads + lines of the canvas overlays (EditorCanvas.cpp)

class EditorApp {
public:
    explicit EditorApp(std::filesystem::path root);
    int run(const std::string& openFile, const std::string& screenshot = "");

private:
    enum class Tool { Brush, Erase, Select, Inspect, Spawn, Flags };

    // Inclusive tile rectangle.
    struct TileRange {
        int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
    };

    // --- startup / main loop / file handling (EditorApp.cpp)
    bool init(const std::string& openFile);
    void prepareScreenshot();
    void frame();
    bool saveScreenshotIfDue(const std::string& file, int frame);
    void openMap(const std::filesystem::path& p);
    void saveMap(bool saveAs);
    void centerOn(const Position& p);
    void setMessage(std::string m);
    std::optional<Position> mouseTile() const;
    sf::Sprite itemSprite(const ItemType& t) const;
    TileRange selectionRange() const;

    // --- input (EditorInput.cpp)
    void processEvent(const sf::Event& e);
    void onMouseWheel(const sf::Event::MouseWheelScrolled& w);
    void onMousePressed(const sf::Event::MouseButtonPressed& m);
    void onMouseReleased(const sf::Event::MouseButtonReleased& m);
    void onMouseMoved(const sf::Event::MouseMoved& m);
    void onKey(const sf::Event::KeyPressed& k);
    bool handleShortcut(const sf::Event::KeyPressed& k);
    void handleKey(sf::Keyboard::Key key);
    void handleCanvasMouse();
    void pickDestination(const Position& p);
    void beginStroke(const char* label);
    void forEachBrushTile(const Position& center, const std::function<void(const Position&)>& fn);
    void applyPaint(const Position& p, bool left);
    void applySelect(const Position& p);
    void applyInspect(const Position& p);
    void applySpawn(const Position& p);
    void applyFlags(const Position& p, bool left);

    // --- canvas (EditorCanvas.cpp)
    void drawCanvas();
    void drawMapBounds();
    TileRange visibleRange(sf::FloatRect visible, int margin, int offset) const;
    void drawFloor(int z, int offset, sf::Color tint, sf::FloatRect visible);
    void drawOverlays(sf::FloatRect visible);
    void addGrid(OverlayMesh& mesh, const TileRange& r);
    void addTileOverlays(OverlayMesh& mesh, const TileRange& r);
    void addCollision(OverlayMesh& mesh, const Tile& t, int x, int y);
    void addTransition(OverlayMesh& mesh, const Tile& t, int x, int y);
    void addStackDepth(const Tile& t, int x, int y);
    void addSpawnAndSelection(OverlayMesh& mesh);
    void addCursor(OverlayMesh& mesh);
    void drawBrushGhost(const Position& p);

    // --- panels (EditorUi.cpp)
    void drawUi();
    void uiMenu();
    void uiFileMenu();
    void uiEditMenu();
    void uiViewMenu();
    void uiMapMenu();
    void requestPropertiesPopup();
    void uiToolbar();
    void uiToolButtons();
    void uiFlagBrush();
    void uiViewToggles();
    void uiPalette();
    bool paletteMatches(const ItemType& t) const;
    void uiPaletteItem(const ItemType& t, int index, int perRow);
    void uiItemTypeEditor();
    void uiItemTypeFields(ItemType& t);
    void uiSheetCombo(ItemType& t);
    void uiItemTypeButtons();
    void uiTileInspector();
    void uiTileDetails(const Position& p);
    void uiTileFlags(const Position& p, const Tile& t);
    void uiStackList(const Tile& t);
    void uiStackButtons(const Position& p);
    void uiItemProperties(const Position& p);
    bool uiTransitionEditor(const Position& p, Item& it);
    bool uiTransitionDestination(Transition& tr);
    bool uiCustomProperties(Item& it);
    void uiValidation();
    void uiStatus();

    // --- modal popups (EditorPopups.cpp)
    void uiPopups();
    void openRequestedPopups();
    void popupNewMap();
    void popupOpenMap();
    void popupSaveAs();
    void popupProperties();
    void popupImport();
    void importTileset();
    int createTypesFromSheet(const std::string& sheetName, const sf::Image& img);

    std::filesystem::path root_;
    sf::RenderWindow window_;
    sf::View view_;
    ItemTypes types_;
    SpriteAtlas atlas_;
    EditorDocument doc_{types_};
    sf::Clock frameClock_;
    sf::Clock animClock_;

    Tool tool_ = Tool::Brush;
    uint16_t brushItem_ = 1;
    int brushSize_ = 1;
    int floor_ = SURFACE_Z;
    float zoom_ = 1.f;
    bool showGrid_ = true, showCollision_ = false, showTransitions_ = true, showLower_ = true, showUpper_ = false, showOrder_ = false;
    bool painting_ = false;
    bool panning_ = false;
    sf::Vector2i panStart_;
    sf::Vector2f panCenter_;
    std::optional<Position> selectedTile_;
    int selectedItem_ = -1;
    bool hasSelection_ = false, selecting_ = false;
    Position selA_, selB_;
    bool pickingDest_ = false;
    uint8_t flagBrush_ = TILE_PROTECTION_ZONE;
    int paletteKind_ = -1;
    char search_[64] = "";
    std::string message_;
    sf::Clock messageTime_;
    std::vector<std::string> validation_;

    // popup state
    bool openNewPopup_ = false, openOpenPopup_ = false, openPropsPopup_ = false, openImportPopup_ = false, openSaveAsPopup_ = false;
    char newId_[64] = "newmap", newName_[64] = "New Map", pathBuf_[260] = "", scriptBuf_[128] = "";
    int newW_ = 64, newH_ = 64, newGround_ = 1, newZ_ = SURFACE_Z;
    char importPath_[260] = "Assets/Tilesets/", importSheet_[64] = "";
    int importKind_ = 3;
};

constexpr float EDITOR_TILE = 32.f;

}  // namespace g2d
