// Keyboard shortcuts, camera control and the canvas tools (brush, erase, select, inspect, spawn, flags).
#include "EditorApp.h"

#include <algorithm>
#include <imgui.h>

namespace g2d {

namespace {
constexpr float T = EDITOR_TILE;
constexpr float ZOOM_STEP = 1.15f;
constexpr float MIN_ZOOM = 0.15f;
constexpr float MAX_ZOOM = 6.f;
constexpr float KEY_SCROLL = T * 4;
} // namespace

void EditorApp::processEvent(const sf::Event& e)
{
	if (e.is<sf::Event::Closed>()) {
		m_window.close();
	}
	if (const auto* r = e.getIf<sf::Event::Resized>()) {
		m_view.setSize(sf::Vector2f(r->size) / m_zoom);
	}
	if (const auto* w = e.getIf<sf::Event::MouseWheelScrolled>()) {
		onMouseWheel(*w);
	}
	if (const auto* m = e.getIf<sf::Event::MouseButtonPressed>()) {
		onMousePressed(*m);
	}
	if (const auto* m = e.getIf<sf::Event::MouseButtonReleased>()) {
		onMouseReleased(*m);
	}
	if (const auto* m = e.getIf<sf::Event::MouseMoved>()) {
		onMouseMoved(*m);
	}
	if (const auto* k = e.getIf<sf::Event::KeyPressed>()) {
		onKey(*k);
	}
}

void EditorApp::onMouseWheel(const sf::Event::MouseWheelScrolled& w)
{
	if (ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	m_zoom = std::clamp(m_zoom * (w.delta > 0 ? ZOOM_STEP : 1 / ZOOM_STEP), MIN_ZOOM, MAX_ZOOM);
	m_view.setSize(sf::Vector2f(m_window.getSize()) / m_zoom);
}

void EditorApp::onMousePressed(const sf::Event::MouseButtonPressed& m)
{
	if (m.button != sf::Mouse::Button::Middle || ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	m_panning = true;
	m_panStart = m.position;
	m_panCenter = m_view.getCenter();
}

void EditorApp::onMouseReleased(const sf::Event::MouseButtonReleased& m)
{
	if (m.button == sf::Mouse::Button::Middle) {
		m_panning = false;
		return;
	}
	if (m.button != sf::Mouse::Button::Left && m.button != sf::Mouse::Button::Right) {
		return;
	}
	if (m_painting) {
		m_document.end();
		m_painting = false;
	}
	m_selecting = false;
}

void EditorApp::onMouseMoved(const sf::Event::MouseMoved& m)
{
	if (m_panning) {
		m_view.setCenter(m_panCenter - sf::Vector2f(m.position - m_panStart) / m_zoom);
	}
}

void EditorApp::onKey(const sf::Event::KeyPressed& k)
{
	if (ImGui::GetIO().WantTextInput) {
		return;
	}
	if (k.control && handleShortcut(k)) {
		return;
	}
	handleKey(k.code);
}

// Ctrl+key commands; returns false when the key is not a shortcut.
bool EditorApp::handleShortcut(const sf::Event::KeyPressed& k)
{
	using K = sf::Keyboard::Key;
	const TileRange s = selectionRange();
	switch (k.code) {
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
			saveMap(k.shift);
			return true;
		case K::C:
			if (m_hasSelection) {
				m_document.copy(s.x0, s.y0, s.x1, s.y1, m_floor);
				setMessage("Copied");
			}
			return true;
		case K::X:
			if (m_hasSelection) {
				m_document.cut(s.x0, s.y0, s.x1, s.y1, m_floor);
				setMessage("Cut");
			}
			return true;
		case K::V:
			if (const auto p = mouseTile()) {
				m_document.paste(*p);
				setMessage("Pasted at " + p->str());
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
				const TileRange s = selectionRange();
				m_document.erase(s.x0, s.y0, s.x1, s.y1, m_floor);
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
		case K::G:
			m_showGrid = !m_showGrid;
			break;
		case K::K:
			togglePermanentChunkAtCursor();
			break;
		case K::Escape:
			m_hasSelection = false;
			m_pickingDest = false;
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
	const auto p = mouseTile();
	if (!p || (!left && !right)) {
		return;
	}
	if (m_pickingDest && left) {
		pickDestination(*p);
		return;
	}
	switch (m_tool) {
		case Tool::Brush:
		case Tool::Erase:
			applyPaint(*p, left);
			break;
		case Tool::Select:
			if (left) {
				applySelect(*p);
			}
			break;
		case Tool::Inspect:
			if (left) {
				applyInspect(*p);
			}
			break;
		case Tool::Spawn:
			if (left) {
				applySpawn(*p);
			}
			break;
		case Tool::Flags:
			applyFlags(*p, left);
			break;
	}
}

// Sets the destination of the selected item's transition to the clicked tile.
void EditorApp::pickDestination(const Position& p)
{
	m_pickingDest = false;
	if (!m_selectedTile || m_selectedItem < 0) {
		return;
	}
	const Tile* t = m_document.map.getTile(*m_selectedTile);
	if (!t || size_t(m_selectedItem) >= t->items().size()) {
		return;
	}
	Item it = t->items()[m_selectedItem];
	if (!it.transition) {
		it.transition = Transition{TransitionType::Teleport, p};
	}
	it.transition->dest = p;
	m_document.replaceItem(*m_selectedTile, m_selectedItem, it);
	setMessage("Transition destination set to " + p.str());
}

// Starts one undo step for the whole mouse stroke.
void EditorApp::beginStroke(const char* label)
{
	if (!m_painting) {
		m_document.begin(label);
		m_painting = true;
	}
}

void EditorApp::forEachBrushTile(const Position& center, const std::function<void(const Position&)>& fn)
{
	const int r = m_brushSize - 1;
	for (int dx = -r / 2; dx <= r - r / 2; ++dx) {
		for (int dy = -r / 2; dy <= r - r / 2; ++dy) {
			const int x = center.x + dx, y = center.y + dy;
			if (x < 0 || y < 0) {
				continue;
			}
			const Position q{uint16_t(x), uint16_t(y), center.z};
			if (Map::isValidPosition(q)) {
				fn(q);
			}
		}
	}
}

void EditorApp::applyPaint(const Position& p, bool left)
{
	const bool place = m_tool == Tool::Brush && left;
	beginStroke(place ? "paint" : "erase");
	if (place) {
		forEachBrushTile(p, [&](const Position& q) { m_document.placeItem(q, Item(m_brushItem)); });
	} else {
		forEachBrushTile(p, [&](const Position& q) { m_document.removeTopItem(q); });
	}
}

void EditorApp::applySelect(const Position& p)
{
	if (!m_selecting) {
		m_selecting = true;
		m_selectionStart = p;
		m_hasSelection = true;
	}
	m_selectionEnd = p;
}

void EditorApp::applyInspect(const Position& p)
{
	if (m_selectedTile != p) {
		m_selectedTile = p;
		m_selectedItem = -1;
	}
}

void EditorApp::applySpawn(const Position& p)
{
	if (m_document.map.spawn == p) {
		return;
	}
	m_document.map.spawn = p;
	m_document.dirty = true;
	setMessage("Spawn set to " + p.str());
}

// Left button sets the flag brush, right button clears it.
void EditorApp::applyFlags(const Position& p, bool left)
{
	beginStroke("flags");
	const Tile* t = m_document.map.getTile(p);
	const uint8_t f = t ? t->flags : 0;
	m_document.setFlags(p, left ? uint8_t(f | m_flagBrush) : uint8_t(f & ~m_flagBrush));
}

} // namespace g2d
