// Keyboard shortcuts, camera control and the canvas tools (brush, erase, select, inspect, spawn, flags,
// monster spawns).
#include "EditorApp.h"

#include <algorithm>
#include <imgui.h>

namespace g2d {

namespace {
constexpr float TILE_SIZE = EDITOR_TILE;
constexpr float ZOOM_STEP = 1.15f;
constexpr float MIN_ZOOM = 0.15f;
constexpr float MAX_ZOOM = 6.f;
constexpr float KEY_SCROLL = TILE_SIZE * 4;
} // namespace

void EditorApp::processEvent(const sf::Event& event)
{
	if (event.is<sf::Event::Closed>()) {
		m_window.close();
	}
	if (const auto* resize = event.getIf<sf::Event::Resized>()) {
		m_view.setSize(sf::Vector2f(resize->size) / m_zoom);
	}
	if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
		onMouseWheel(*wheel);
	}
	if (const auto* mousePress = event.getIf<sf::Event::MouseButtonPressed>()) {
		onMousePressed(*mousePress);
	}
	if (const auto* mouseRelease = event.getIf<sf::Event::MouseButtonReleased>()) {
		onMouseReleased(*mouseRelease);
	}
	if (const auto* mouseMove = event.getIf<sf::Event::MouseMoved>()) {
		onMouseMoved(*mouseMove);
	}
	if (const auto* keyPress = event.getIf<sf::Event::KeyPressed>()) {
		onKey(*keyPress);
	}
}

void EditorApp::onMouseWheel(const sf::Event::MouseWheelScrolled& wheel)
{
	if (ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	m_zoom = std::clamp(m_zoom * (wheel.delta > 0 ? ZOOM_STEP : 1 / ZOOM_STEP), MIN_ZOOM, MAX_ZOOM);
	m_view.setSize(sf::Vector2f(m_window.getSize()) / m_zoom);
}

void EditorApp::onMousePressed(const sf::Event::MouseButtonPressed& mousePress)
{
	if (mousePress.button != sf::Mouse::Button::Middle || ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	m_panning = true;
	m_panStart = mousePress.position;
	m_panCenter = m_view.getCenter();
}

void EditorApp::onMouseReleased(const sf::Event::MouseButtonReleased& mouseRelease)
{
	if (mouseRelease.button == sf::Mouse::Button::Middle) {
		m_panning = false;
		return;
	}
	if (mouseRelease.button != sf::Mouse::Button::Left && mouseRelease.button != sf::Mouse::Button::Right) {
		return;
	}
	if (m_painting) {
		m_document.end();
		m_painting = false;
	}
	m_selecting = false;
}

void EditorApp::onMouseMoved(const sf::Event::MouseMoved& mouseMove)
{
	if (m_panning) {
		m_view.setCenter(m_panCenter - sf::Vector2f(mouseMove.position - m_panStart) / m_zoom);
	}
}

void EditorApp::onKey(const sf::Event::KeyPressed& keyPress)
{
	if (ImGui::GetIO().WantTextInput) {
		return;
	}
	if (keyPress.control && handleShortcut(keyPress)) {
		return;
	}
	if (m_assetCreator.hasFocus()) {
		return; // single keys (tools, arrows) belong to the Asset Creator while it has the focus
	}
	handleKey(keyPress.code);
}

// Ctrl+key commands; returns false when the key is not a shortcut.
bool EditorApp::handleShortcut(const sf::Event::KeyPressed& keyPress)
{
	using K = sf::Keyboard::Key;
	const TileRange selection = selectionRange();
	switch (keyPress.code) {
		case K::Z:
			if (m_document.undo()) {
				setMessage("Undo");
			}
			return true;
		case K::Y:
			if (m_document.redo()) {
				setMessage("Redo");
			}
			return true;
		case K::S:
			saveMap(keyPress.shift);
			return true;
		case K::A:
			if (!keyPress.shift) {
				return false;
			}
			openAssetCreator();
			return true;
		case K::C:
			if (m_hasSelection) {
				m_document.copy(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
				setMessage("Copied");
			}
			return true;
		case K::X:
			if (m_hasSelection) {
				m_document.cut(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
				setMessage("Cut");
			}
			return true;
		case K::V:
			if (const auto tilePosition = mouseTile()) {
				m_document.paste(*tilePosition);
				setMessage("Pasted at " + tilePosition->str());
			}
			return true;
		default:
			return false;
	}
}

// Permanent chunks stay in server memory forever (spawn towns, event areas).
void EditorApp::togglePermanentChunkAtCursor()
{
	const auto tile = mouseTile();
	if (!tile) {
		return;
	}
	const ChunkKey chunk = Map::chunkKeyOf(*tile);
	const bool permanent = !m_document.map.isChunkPermanent(chunk);
	m_document.setChunkPermanent(chunk, permanent);
	setMessage("Chunk " + std::to_string(Map::chunkX(chunk)) + "," + std::to_string(Map::chunkY(chunk)) +
	           (permanent ? " is permanent" : " is no longer permanent"));
}

void EditorApp::handleKey(sf::Keyboard::Key key)
{
	using K = sf::Keyboard::Key;
	switch (key) {
		case K::Delete:
			if (m_hasSelection) {
				const TileRange selection = selectionRange();
				m_document.erase(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
			}
			break;
		case K::PageUp:
			m_floor = std::max(0, m_floor - 1);
			break;
		case K::PageDown:
			m_floor = std::min(MAX_Z, m_floor + 1);
			break;
		case K::B:
			m_tool = Tool::Brush;
			break;
		case K::E:
			m_tool = Tool::Erase;
			break;
		case K::S:
			m_tool = Tool::Select;
			break;
		case K::I:
			m_tool = Tool::Inspect;
			break;
		case K::P:
			m_tool = Tool::Spawn;
			break;
		case K::F:
			m_tool = Tool::Flags;
			break;
		case K::M:
			m_tool = Tool::Monsters;
			break;
		case K::G:
			m_showGrid = !m_showGrid;
			break;
		case K::K:
			togglePermanentChunkAtCursor();
			break;
		case K::Escape:
			m_hasSelection = false;
			m_pickingDest = false;
			m_pickingSpawnCenter = false;
			break;
		case K::Left:
			m_view.move({-KEY_SCROLL, 0});
			break;
		case K::Right:
			m_view.move({KEY_SCROLL, 0});
			break;
		case K::Up:
			m_view.move({0, -KEY_SCROLL});
			break;
		case K::Down:
			m_view.move({0, KEY_SCROLL});
			break;
		default:
			break;
	}
}

// ------------------------------------------------------------------ canvas tools

void EditorApp::handleCanvasMouse()
{
	if (ImGui::GetIO().WantCaptureMouse || !m_window.hasFocus()) {
		return;
	}
	const bool left = sf::Mouse::isButtonPressed(sf::Mouse::Button::Left);
	const bool right = sf::Mouse::isButtonPressed(sf::Mouse::Button::Right);
	const auto tilePosition = mouseTile();
	if (!tilePosition || (!left && !right)) {
		return;
	}
	if (m_pickingDest && left) {
		pickDestination(*tilePosition);
		return;
	}
	if (m_pickingSpawnCenter && left) {
		m_pickingSpawnCenter = false;
		if (m_selectedSpawn && m_spawnFile.setCenter(*m_selectedSpawn, *tilePosition)) {
			setMessage("Spawn moved to " + tilePosition->str());
		}
		return;
	}
	switch (m_tool) {
		case Tool::Brush:
		case Tool::Erase:
			applyPaint(*tilePosition, left);
			break;
		case Tool::Select:
			if (left) {
				applySelect(*tilePosition);
			}
			break;
		case Tool::Inspect:
			if (left) {
				applyInspect(*tilePosition);
			}
			break;
		case Tool::Spawn:
			if (left) {
				applySpawn(*tilePosition);
			}
			break;
		case Tool::Flags:
			applyFlags(*tilePosition, left);
			break;
		case Tool::Monsters:
			if (left) {
				applyMonsterSpawnTool(*tilePosition);
			}
			break;
	}
}

// Sets the destination of the selected item's transition to the clicked tile.
void EditorApp::pickDestination(const Position& position)
{
	m_pickingDest = false;
	if (!m_selectedTile || m_selectedItem < 0) {
		return;
	}
	const Tile* tile = m_document.map.getTile(*m_selectedTile);
	if (!tile || size_t(m_selectedItem) >= tile->items().size()) {
		return;
	}
	Item item = tile->items()[m_selectedItem];
	if (!item.transition) {
		item.transition = Transition{TransitionType::Teleport, position};
	}
	item.transition->destination = position;
	m_document.replaceItem(*m_selectedTile, m_selectedItem, item);
	setMessage("Transition destination set to " + position.str());
}

// Starts one undo step for the whole mouse stroke.
void EditorApp::beginStroke(const char* label)
{
	if (!m_painting) {
		m_document.begin(label);
		m_painting = true;
	}
}

void EditorApp::forEachBrushTile(const Position& center, const std::function<void(const Position&)>& visit)
{
	const int radius = m_brushSize - 1;
	for (int deltaX = -radius / 2; deltaX <= radius - radius / 2; ++deltaX) {
		for (int deltaY = -radius / 2; deltaY <= radius - radius / 2; ++deltaY) {
			const int x = center.x + deltaX, y = center.y + deltaY;
			if (x < 0 || y < 0) {
				continue;
			}
			const Position brushPosition{uint16_t(x), uint16_t(y), center.z};
			if (Map::isValidPosition(brushPosition)) {
				visit(brushPosition);
			}
		}
	}
}

void EditorApp::applyPaint(const Position& position, bool left)
{
	const bool place = m_tool == Tool::Brush && left;
	beginStroke(place ? "paint" : "erase");
	if (place) {
		forEachBrushTile(
		    position, [&](const Position& brushPosition) { m_document.placeItem(brushPosition, Item(m_brushItem)); });
	} else {
		forEachBrushTile(position, [&](const Position& brushPosition) { m_document.removeTopItem(brushPosition); });
	}
}

void EditorApp::applySelect(const Position& position)
{
	if (!m_selecting) {
		m_selecting = true;
		m_selectionStart = position;
		m_hasSelection = true;
	}
	m_selectionEnd = position;
}

void EditorApp::applyInspect(const Position& position)
{
	if (m_selectedTile != position) {
		m_selectedTile = position;
		m_selectedItem = -1;
	}
}

void EditorApp::applySpawn(const Position& position)
{
	if (m_document.map.spawn == position) {
		return;
	}
	m_document.map.spawn = position;
	m_document.dirty = true;
	setMessage("Spawn set to " + position.str());
}

// Left button sets the flag brush, right button clears it.
void EditorApp::applyFlags(const Position& position, bool left)
{
	beginStroke("flags");
	const Tile* tile = m_document.map.getTile(position);
	const uint8_t flags = tile ? tile->flags : 0;
	m_document.setFlags(position, left ? uint8_t(flags | m_flagBrush) : uint8_t(flags & ~m_flagBrush));
}

} // namespace g2d
