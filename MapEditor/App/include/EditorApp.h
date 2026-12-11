#pragma once
#include "AssetCreator/AssetKinds.h"
#include "AssetCreatorWindow.h"
#include "Sprite/AnimationTimers.h"
#include "EditorDocument.h"
#include "Render/SpriteAtlas.h"
#include "SpawnFile.h"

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
	// Opens the Asset Creator once the editor is up, showing `imagePath` (inside Assets/) when given.
	void openAssetCreatorAtStart(std::string imagePath) { m_assetCreatorAtStart = std::move(imagePath); }

private:
	enum class Tool
	{
		Brush,
		Erase,
		Select,
		Inspect,
		Spawn,
		Flags,
		Monsters
	};

	// Inclusive tile rectangle.
	struct TileRange
	{
		int minX = 0, minY = 0, maxX = -1, maxY = -1;
	};

	// --- startup / main loop / file handling (EditorApp.cpp)
	bool init(const std::string& openFile);
	void prepareScreenshot();
	void frame();
	bool saveScreenshotIfDue(const std::string& file, int frame);
	void openMap(const std::filesystem::path& path);
	void saveMap(bool saveAs);
	void centerOn(const Position& position);
	void setMessage(std::string message);
	std::optional<Position> mouseTile() const;
	sf::Sprite itemSprite(const ItemType& itemType) const;
	TileRange selectionRange() const;

	// --- input (EditorInput.cpp)
	void processEvent(const sf::Event& event);
	void onMouseWheel(const sf::Event::MouseWheelScrolled& wheel);
	void onMousePressed(const sf::Event::MouseButtonPressed& mousePress);
	void onMouseReleased(const sf::Event::MouseButtonReleased& mouseRelease);
	void onMouseMoved(const sf::Event::MouseMoved& mouseMove);
	void onKey(const sf::Event::KeyPressed& keyPress);
	bool handleShortcut(const sf::Event::KeyPressed& keyPress);
	void handleKey(sf::Keyboard::Key key);
	void handleCanvasMouse();
	void pickDestination(const Position& position);
	void beginStroke(const char* label);
	void forEachBrushTile(const Position& center, const std::function<void(const Position&)>& visit);
	void applyPaint(const Position& position, bool left);
	void applySelect(const Position& position);
	void applyInspect(const Position& position);
	void applySpawn(const Position& position);
	void applyFlags(const Position& position, bool left);
	void applyMonsterSpawnTool(const Position& position);

	// --- canvas (EditorCanvas.cpp)
	void drawCanvas();
	void drawWorldBackground();
	TileRange visibleRange(sf::FloatRect visible, int margin, int offset) const;
	void drawFloor(int z, int offset, sf::Color tint, sf::FloatRect visible);
	void drawOverlays(sf::FloatRect visible);
	void addGrid(OverlayMesh& mesh, const TileRange& range);
	void addChunkOverlays(OverlayMesh& mesh, const TileRange& range);
	void addTileOverlays(OverlayMesh& mesh, const TileRange& range);
	void addCollision(OverlayMesh& mesh, const Tile& tile, int x, int y);
	void addTransition(OverlayMesh& mesh, const Tile& tile, int x, int y);
	void addStackDepth(const Tile& tile, int x, int y);
	void addSpawnAndSelection(OverlayMesh& mesh);
	void addMonsterSpawns(OverlayMesh& mesh);
	void addCursor(OverlayMesh& mesh);
	void drawBrushGhost(const Position& position);

	// --- panels (EditorUi.cpp)
	void drawUi();
	void uiMenu();
	void uiFileMenu();
	void uiEditMenu();
	void uiViewMenu();
	void uiMapMenu();
	void uiAssetsMenu();
	void saveItemTypes();
	void requestPropertiesPopup();
	void togglePermanentChunkAtCursor();
	void uiToolbar();
	void uiToolButtons();
	void uiFlagBrush();
	void uiViewToggles();
	void uiPalette();
	bool paletteMatches(const ItemType& itemType) const;
	void uiPaletteItem(const ItemType& itemType, int index, int perRow);
	void uiItemTypeEditor();
	void uiItemTypeFields(ItemType& itemType);
	void uiSheetCombo(ItemType& itemType);
	void uiItemTypeButtons();
	void uiTileInspector();
	void uiTileDetails(const Position& position);
	void uiTileFlags(const Position& position, const Tile& tile);
	void uiStackList(const Tile& tile);
	void uiStackButtons(const Position& position);
	void uiItemProperties(const Position& position);
	bool uiTransitionEditor(const Position& position, Item& item);
	bool uiTransitionDestination(Transition& transition);
	bool uiCustomProperties(Item& item);
	void uiValidation();
	void uiStatus();

	// --- monster spawns: Lua/world/spawns.lua (EditorSpawns.cpp)
	std::filesystem::path spawnFilePath() const;
	void loadSpawns();
	void saveSpawns();
	void uiSpawnPanel();
	void uiSpawnFileButtons();
	void uiSpawnList();
	void uiSpawnDetails(size_t spawnIndex);
	void uiSpawnMonsters(size_t spawnIndex);
	void uiAddMonster(size_t spawnIndex);
	void uiNewSpawn();
	void selectSpawn(std::optional<size_t> spawnIndex, bool focus);

	// --- modal popups (EditorPopups.cpp)
	void uiPopups();
	void openRequestedPopups();
	void popupNewMap();
	void popupOpenMap();
	void popupSaveAs();
	void popupProperties();
	void popupImport();
	void importTileset();
	int createTypesFromSheet(const std::string& sheetName, const sf::Image& image);

	std::filesystem::path m_root;
	sf::RenderWindow m_window;
	sf::View m_view;
	Assets m_assets;                     // every asset definition (Data/assets.json and the files it lists)
	ItemTypes& m_types = m_assets.items; // shorthand for the item definitions
	SpriteAtlas m_atlas;
	AnimationTimers m_animationTimers; // one timer per animation group
	EditorDocument m_document{m_types};
	sf::Clock m_frameClock;
	sf::Clock m_animationClock;
	int m_spriteFrame = 0; // frame edited in the item type editor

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

	// monster spawns
	SpawnFile m_spawnFile;
	std::string m_spawnLoadError; // set when the file could not be read: saving is then disabled
	std::optional<size_t> m_selectedSpawn;
	std::optional<Position> m_spawnClickTile; // last tile clicked with the Monsters tool outside any spawn
	bool m_showMonsterSpawns = true;
	bool m_pickingSpawnCenter = false;
	int m_newMonsterIndex = 0, m_newMonsterCount = 1;
	int m_newSpawnRadius = 3, m_newSpawnRespawn = 30;

	// popup state
	bool m_openNewPopup = false, m_openOpenPopup = false, m_openPropertiesPopup = false, m_openImportPopup = false,
	     m_openSaveAsPopup = false;
	char m_newMapId[64] = "newmap", m_newMapName[64] = "New Map", m_pathInput[260] = "";
	// New map: size of the initially filled ground area (the world itself is unbounded).
	int m_newMapWidth = 64, m_newMapHeight = 64, m_newMapGround = 1, m_newMapFloor = SURFACE_Z;
	char m_importPath[260] = "Assets/Tilesets/", m_importSheet[64] = "";
	int m_importKind = 3;
	void uiSpriteFields(SpriteDefinition& sprite);
	void spritesEdited(); // regroups the animations after an edit in the item type editor

	// --- Asset Creator (EditorAssetCreator.cpp)
	void openAssetCreator();
	void assetsCommitted(const CommitReport& report); // takes the committed items and sheets into the editor
	void assetCommitRestored(const CommitReport& report);

	AssetKindRegistry m_assetKinds = AssetKindRegistry::withBuiltInKinds();
	AssetCreatorWindow m_assetCreator{m_root, m_assetKinds};
	std::optional<std::string> m_assetCreatorAtStart;
};

constexpr float EDITOR_TILE = 32.f;

} // namespace g2d
