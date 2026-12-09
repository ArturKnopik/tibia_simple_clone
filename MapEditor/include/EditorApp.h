#pragma once
#include "EditorDocument.h"
#include "Render/SpriteAtlas.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace g2d {

struct OverlayMesh; // quads + lines of the canvas overlays (EditorCanvas.cpp)

class EditorApp
{
public:
	explicit EditorApp(std::filesystem::path root);
	int run(const std::string& openFile, const std::string& screenshot = "");

private:
	enum class Tool
	{
		Brush,
		Erase,
		Select,
		Inspect,
		Spawn,
		Flags
	};

	// Inclusive tile rectangle.
	struct TileRange
	{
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
	void drawWorldBackground();
	TileRange visibleRange(sf::FloatRect visible, int margin, int offset) const;
	void drawFloor(int z, int offset, sf::Color tint, sf::FloatRect visible);
	void drawOverlays(sf::FloatRect visible);
	void addGrid(OverlayMesh& mesh, const TileRange& r);
	void addChunkOverlays(OverlayMesh& mesh, const TileRange& r);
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
	void togglePermanentChunkAtCursor();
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

	std::filesystem::path m_root;
	sf::RenderWindow m_window;
	sf::View m_view;
	ItemTypes m_types;
	SpriteAtlas m_atlas;
	EditorDocument m_document{m_types};
	sf::Clock m_frameClock;
	sf::Clock m_animClock;

	Tool m_tool = Tool::Brush;
	uint16_t m_brushItem = 1;
	int m_brushSize = 1;
	int m_floor = SURFACE_Z;
	float m_zoom = 1.f;
	bool m_showGrid = true, m_showCollision = false, m_showTransitions = true, m_showLower = true, m_showUpper = false,
	     m_showOrder = false;
	bool m_painting = false;
	bool m_panning = false;
	sf::Vector2i m_panStart;
	sf::Vector2f m_panCenter;
	std::optional<Position> m_selectedTile;
	int m_selectedItem = -1;
	bool m_hasSelection = false, m_selecting = false;
	Position m_selectionStart, m_selectionEnd;
	bool m_pickingDest = false;
	uint8_t m_flagBrush = TILE_PROTECTION_ZONE;
	int m_paletteKind = -1;
	char m_search[64] = "";
	std::string m_message;
	sf::Clock m_messageTime;
	std::vector<std::string> m_validation;

	// popup state
	bool m_openNewPopup = false, m_openOpenPopup = false, m_openPropsPopup = false, m_openImportPopup = false,
	     m_openSaveAsPopup = false;
	char m_newMapId[64] = "newmap", m_newMapName[64] = "New Map", m_pathInput[260] = "";
	// New map: size of the initially filled ground area (the world itself is unbounded).
	int m_newMapWidth = 64, m_newMapHeight = 64, m_newMapGround = 1, m_newMapFloor = SURFACE_Z;
	char m_importPath[260] = "Assets/Tilesets/", m_importSheet[64] = "";
	int m_importKind = 3;
};

constexpr float EDITOR_TILE = 32.f;

} // namespace g2d
