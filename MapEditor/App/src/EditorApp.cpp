// Startup, main loop, map file handling and small shared helpers of the editor.
#include "EditorApp.h"

#include "Core/Log.h"

#include <algorithm>
#include <cstdio>
#include <imgui-SFML.h>
#include <imgui.h>

namespace g2d {

namespace {
constexpr float TILE_SIZE = EDITOR_TILE;
constexpr int SCREENSHOT_FRAME = 30;

// imgui 1.92 bakes glyphs lazily and queues partial texture uploads. imgui-sfml 3.0 uploads each
// rectangle with sf::Texture::update(), which expects tightly packed rows, but the pixels come from
// the atlas with the full atlas width as row pitch - so every glyph baked after the first frame
// lands sheared and looks blurry/garbled. Widening each queued rectangle to whole atlas rows makes
// the source rows contiguous, so the upload is correct.
void widenPendingFontUploadsToFullRows()
{
	for (ImTextureData* texture : ImGui::GetPlatformIO().Textures) {
		if (texture->Status != ImTextureStatus_WantUpdates) {
			continue;
		}
		for (ImTextureRect& rect : texture->Updates) {
			rect.x = 0;
			rect.w = static_cast<unsigned short>(texture->Width);
		}
	}
}
} // namespace

EditorApp::EditorApp(std::filesystem::path root) : m_root(std::move(root)) {}

int EditorApp::run(const std::string& openFile, const std::string& screenshot)
{
	if (!init(openFile)) {
		return 1;
	}
	if (!screenshot.empty()) {
		prepareScreenshot();
	}
	int frames = 0;
	while (m_window.isOpen()) {
		frame();
		if (!screenshot.empty() && saveScreenshotIfDue(screenshot, ++frames)) {
			m_window.close();
		}
		m_window.display();
	}
	ImGui::SFML::Shutdown();
	return 0;
}

bool EditorApp::init(const std::string& openFile)
{
	std::string error;
	if (!m_assets.load(m_root / "Data" / "assets.json", error) || !m_atlas.load(m_assets, m_root, error)) {
		log::error("Cannot load the assets: {}", error);
		return false;
	}
	m_animationTimers.reset(m_assets.animationGroups());
	m_window.create(sf::VideoMode({1600, 900}), "Game2D Map Editor");
	m_window.setFramerateLimit(60);
	if (!ImGui::SFML::Init(m_window)) {
		return false;
	}
	ImGuiIO& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	// imgui-sfml built against imgui 1.92 ignores Init's loadDefaultFont, and its Update() asserts
	// (debug builds) that a font exists - so add the default one ourselves.
	if (io.Fonts->Fonts.Size == 0) {
		io.Fonts->AddFontDefault();
	}
	m_view = sf::View(sf::FloatRect({0, 0}, sf::Vector2f(m_window.getSize())));
	if (!openFile.empty()) {
		openMap(openFile);
	} else {
		m_document.newMap("newmap", "New Map", 64, 64, 1);
	}
	centerOn(m_document.map.spawn);
	m_floor = m_document.map.spawn.z;
	loadSpawns();
	if (m_assetCreatorAtStart) {
		openAssetCreator();
		if (!m_assetCreatorAtStart->empty()) {
			m_assetCreator.showImage(*m_assetCreatorAtStart);
		}
	}
	return true;
}

// Automated check: inspect the tower stairs with the collision overlay.
void EditorApp::prepareScreenshot()
{
	m_selectedTile = Position{31, 6, 7};
	m_selectedItem = 1;
	m_tool = Tool::Inspect;
	m_showCollision = true;
	m_view.setCenter({26 * TILE_SIZE, 10 * TILE_SIZE});
	m_validation = m_document.validate();
}

void EditorApp::frame()
{
	while (const std::optional event = m_window.pollEvent()) {
		ImGui::SFML::ProcessEvent(m_window, *event);
		processEvent(*event);
	}
	ImGui::SFML::Update(m_window, m_frameClock.restart());
	handleCanvasMouse();
	drawUi();
	m_window.clear(sf::Color(25, 25, 30));
	drawCanvas();
	widenPendingFontUploadsToFullRows();
	ImGui::SFML::Render(m_window);
}

bool EditorApp::saveScreenshotIfDue(const std::string& file, int frame)
{
	if (frame != SCREENSHOT_FRAME) {
		return false;
	}
	sf::Texture texture(m_window.getSize());
	texture.update(m_window);
	(void)texture.copyToImage().saveToFile(file);
	return true;
}

// ------------------------------------------------------------------ files

void EditorApp::openMap(const std::filesystem::path& path)
{
	std::string error;
	const auto full = path.is_absolute() ? path : m_root / path;
	if (!m_document.load(full, error)) {
		setMessage("Open failed: " + error);
		return;
	}
	m_floor = m_document.map.spawn.z;
	centerOn(m_document.map.spawn);
	m_selectedTile.reset();
	m_hasSelection = false;
	m_validation.clear();
	setMessage("Opened " + full.string());
}

void EditorApp::saveMap(bool saveAs)
{
	if (m_spawnFile.dirty) {
		saveSpawns();
	}
	if (saveAs || m_document.path.empty()) {
		std::snprintf(m_pathInput, sizeof(m_pathInput), "Maps/%s.json", m_document.map.id.c_str());
		m_openSaveAsPopup = true;
		return;
	}
	std::string error;
	if (m_document.save(m_document.path, error)) {
		setMessage("Saved " + m_document.path.string());
	} else {
		setMessage("Save failed: " + error);
	}
}

// ------------------------------------------------------------------ helpers

void EditorApp::centerOn(const Position& position)
{
	m_view.setCenter({position.x * TILE_SIZE, position.y * TILE_SIZE});
}

void EditorApp::setMessage(std::string message)
{
	m_message = std::move(message);
	m_messageTime.restart();
}

std::optional<Position> EditorApp::mouseTile() const
{
	const sf::Vector2f worldPoint = m_window.mapPixelToCoords(sf::Mouse::getPosition(m_window), m_view);
	if (worldPoint.x < 0 || worldPoint.y < 0) {
		return std::nullopt;
	}
	const Position position{uint16_t(worldPoint.x / TILE_SIZE), uint16_t(worldPoint.y / TILE_SIZE), uint8_t(m_floor)};
	if (!Map::isValidPosition(position)) {
		return std::nullopt;
	}
	return position;
}

sf::Sprite EditorApp::itemSprite(const ItemType& itemType) const
{
	static const sf::Texture empty;
	const sf::Texture* texture = m_atlas.sheet(itemType.sprite.sheet);
	sf::Sprite sprite(texture ? *texture : empty);
	if (texture) {
		sprite.setTextureRect(SpriteAtlas::frameRect(itemType.sprite));
	}
	return sprite;
}

EditorApp::TileRange EditorApp::selectionRange() const
{
	return {std::min(m_selectionStart.x, m_selectionEnd.x), std::min(m_selectionStart.y, m_selectionEnd.y),
	        std::max(m_selectionStart.x, m_selectionEnd.x), std::max(m_selectionStart.y, m_selectionEnd.y)};
}

} // namespace g2d
