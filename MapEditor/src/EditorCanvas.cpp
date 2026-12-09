// Map canvas: floors (same draw order as the game client) and editor overlays.
#include "EditorApp.h"

#include <algorithm>
#include <format>
#include <imgui.h>

namespace g2d {

namespace {

constexpr float T = EDITOR_TILE;
constexpr int MAX_ELEVATION = 24;
constexpr float GRID_MIN_ZOOM = 0.4f;
constexpr float LABEL_MIN_ZOOM = 0.7f;
constexpr float DEPTH_MIN_ZOOM = 0.8f;

// Collects triangles for one texture and draws them when the texture changes, so the draw order
// of items is preserved even when neighbouring items live on different sprite sheets.
class SpriteBatch
{
public:
	explicit SpriteBatch(sf::RenderTarget& target) : m_target(target) {}
	~SpriteBatch() { flush(); }

	sf::VertexArray& use(const sf::Texture* texture)
	{
		if (texture != m_texture) {
			flush();
			m_texture = texture;
		}
		return m_vertices;
	}

	void flush()
	{
		if (m_texture && m_vertices.getVertexCount() > 0) {
			m_target.draw(m_vertices, sf::RenderStates(m_texture));
		}
		m_vertices.clear();
	}

private:
	sf::RenderTarget& m_target;
	const sf::Texture* m_texture = nullptr;
	sf::VertexArray m_vertices{sf::PrimitiveType::Triangles};
};

ImU32 imColor(sf::Color c) { return IM_COL32(c.r, c.g, c.b, 255); }

sf::Color transitionColor(const Transition& tr, int floor)
{
	if (tr.dest.z != floor) {
		return {255, 220, 60, 220};
	}
	return {80, 200, 255, 220};
}

} // namespace

struct OverlayMesh
{
	sf::VertexArray quads{sf::PrimitiveType::Triangles};
	sf::VertexArray lines{sf::PrimitiveType::Lines};

	void quad(float x, float y, float w, float h, sf::Color c)
	{
		for (sf::Vector2f v : {sf::Vector2f{x, y}, {x + w, y}, {x + w, y + h}, {x, y}, {x + w, y + h}, {x, y + h}}) {
			quads.append(sf::Vertex{v, c});
		}
	}

	void line(sf::Vector2f a, sf::Vector2f b, sf::Color c)
	{
		lines.append(sf::Vertex{a, c});
		lines.append(sf::Vertex{b, c});
	}

	void frame(float x, float y, float size, sf::Color c)
	{
		line({x, y}, {x + size, y}, c);
		line({x + size, y}, {x + size, y + size}, c);
		line({x + size, y + size}, {x, y + size}, c);
		line({x, y + size}, {x, y}, c);
	}
};

void EditorApp::drawCanvas()
{
	m_window.setView(m_view);
	const sf::FloatRect vis(m_view.getCenter() - m_view.getSize() / 2.f, m_view.getSize());
	drawWorldBackground();
	// neighbouring floors use the same perspective offset as the game client
	if (m_showLower && m_floor < MAX_Z) {
		drawFloor(m_floor + 1, -1, sf::Color(110, 110, 130, 255), vis);
	}
	drawFloor(m_floor, 0, sf::Color::White, vis);
	if (m_showUpper && m_floor > 0) {
		drawFloor(m_floor - 1, 1, sf::Color(255, 255, 255, 90), vis);
	}
	drawOverlays(vis);
}

// The world is unbounded: only the coordinate space (x, y >= 0) gets a background.
void EditorApp::drawWorldBackground()
{
	sf::RectangleShape world({float(MAX_COORDINATE + 1) * T, float(MAX_COORDINATE + 1) * T});
	world.setFillColor(sf::Color(40, 40, 48));
	m_window.draw(world);
}

// Tiles of the map inside the visible rectangle, widened by `margin` and shifted by the floor offset.
EditorApp::TileRange EditorApp::visibleRange(sf::FloatRect vis, int margin, int offset) const
{
	TileRange r;
	r.x0 = std::max(0, int(vis.position.x / T) - margin + offset);
	r.y0 = std::max(0, int(vis.position.y / T) - margin + offset);
	r.x1 = std::min(MAX_COORDINATE, int((vis.position.x + vis.size.x) / T) + 1 + offset);
	r.y1 = std::min(MAX_COORDINATE, int((vis.position.y + vis.size.y) / T) + 1 + offset);
	return r;
}

// One pass in (y, x) order. Per tile: the item stack bottom -> top with elevation, then that tile's
// "top" items (lintels, roof edges), so a later tile's wall correctly covers an earlier tile's lintel.
void EditorApp::drawFloor(int z, int offset, sf::Color tint, sf::FloatRect vis)
{
	const int64_t ms = m_animClock.getElapsedTime().asMilliseconds();
	const TileRange r = visibleRange(vis, 1, offset);
	SpriteBatch batch(m_window);
	auto append = [&](const ItemType& type, sf::Vector2f pos) {
		m_atlas.appendItem(batch.use(m_atlas.sheet(type.sprite.sheet)), type, pos, ms, tint);
	};
	for (int y = r.y0; y <= r.y1; ++y) {
		for (int x = r.x0; x <= r.x1; ++x) {
			const Tile* t = m_document.map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)});
			if (!t) {
				continue;
			}
			const sf::Vector2f base((x - offset) * T, (y - offset) * T);
			int elevation = 0;
			for (const Item& it : t->items()) {
				const ItemType* type = m_types.get(it.typeId);
				if (!type || type->kind == ItemKind::Top) {
					continue;
				}
				append(*type, base - sf::Vector2f(float(elevation), float(elevation)));
				elevation = std::min(MAX_ELEVATION, elevation + type->elevation);
			}
			for (const Item& it : t->items()) {
				const ItemType* type = m_types.get(it.typeId);
				if (type && type->kind == ItemKind::Top) {
					append(*type, base);
				}
			}
		}
	}
}

// ------------------------------------------------------------------ overlays

void EditorApp::drawOverlays(sf::FloatRect vis)
{
	const TileRange r = visibleRange(vis, 0, 0);
	OverlayMesh mesh;
	if (m_showGrid && m_zoom > GRID_MIN_ZOOM) {
		addGrid(mesh, r);
	}
	addTileOverlays(mesh, r);
	addChunkOverlays(mesh, r);
	addSpawnAndSelection(mesh);
	addCursor(mesh);
	m_window.draw(mesh.quads);
	m_window.draw(mesh.lines);
}

void EditorApp::addGrid(OverlayMesh& mesh, const TileRange& r)
{
	const sf::Color g(255, 255, 255, 25);
	for (int x = r.x0; x <= r.x1 + 1; ++x) {
		mesh.line({x * T, r.y0 * T}, {x * T, (r.y1 + 1) * T}, g);
	}
	for (int y = r.y0; y <= r.y1 + 1; ++y) {
		mesh.line({r.x0 * T, y * T}, {(r.x1 + 1) * T, y * T}, g);
	}
}

// Chunk borders (with the grid) and permanent chunks (always, tinted).
void EditorApp::addChunkOverlays(OverlayMesh& mesh, const TileRange& r)
{
	const sf::Color borderColor(120, 160, 255, 70), permanentFill(80, 140, 255, 28),
	    permanentBorder(110, 170, 255, 200);
	const int chunkSize = Map::CHUNK_SIZE;
	for (int chunkX = r.x0 / chunkSize; chunkX <= r.x1 / chunkSize; ++chunkX) {
		for (int chunkY = r.y0 / chunkSize; chunkY <= r.y1 / chunkSize; ++chunkY) {
			const float left = float(chunkX * chunkSize) * T, top = float(chunkY * chunkSize) * T,
			            size = float(chunkSize) * T;
			const bool permanent = m_document.map.isChunkPermanent(Map::chunkKey(chunkX, chunkY));
			if (permanent) {
				mesh.quad(left, top, size, size, permanentFill);
			}
			if (permanent || m_showGrid) {
				const sf::Color color = permanent ? permanentBorder : borderColor;
				mesh.line({left, top}, {left + size, top}, color);
				mesh.line({left, top}, {left, top + size}, color);
				mesh.line({left + size, top}, {left + size, top + size}, color);
				mesh.line({left, top + size}, {left + size, top + size}, color);
			}
		}
	}
}

void EditorApp::addTileOverlays(OverlayMesh& mesh, const TileRange& r)
{
	for (int y = r.y0; y <= r.y1; ++y) {
		for (int x = r.x0; x <= r.x1; ++x) {
			const Tile* t = m_document.map.getTile({uint16_t(x), uint16_t(y), uint8_t(m_floor)});
			if (!t) {
				continue;
			}
			if (m_showCollision) {
				addCollision(mesh, *t, x, y);
			}
			if (m_showTransitions) {
				addTransition(mesh, *t, x, y);
			}
			if (m_showOrder && m_zoom > DEPTH_MIN_ZOOM) {
				addStackDepth(*t, x, y);
			}
		}
	}
}

void EditorApp::addCollision(OverlayMesh& mesh, const Tile& t, int x, int y)
{
	if (!t.isWalkable(m_types)) {
		mesh.quad(x * T, y * T, T, T, sf::Color(255, 40, 40, 80));
	}
	if (t.flags & TILE_PROTECTION_ZONE) {
		mesh.quad(x * T + 4, y * T + 4, T - 8, T - 8, sf::Color(60, 255, 60, 60));
	}
}

// Marker, a line to a destination on the same floor and a text label.
void EditorApp::addTransition(OverlayMesh& mesh, const Tile& t, int x, int y)
{
	const Item* item = t.transitionItem();
	if (!item) {
		return;
	}
	const Transition& tr = *item->transition;
	const sf::Color c = transitionColor(tr, m_floor);
	mesh.quad(x * T + 2, y * T + 2, 8, 8, c);
	if (tr.dest.z == m_floor) {
		mesh.line({x * T + T / 2, y * T + T / 2}, {tr.dest.x * T + T / 2, tr.dest.y * T + T / 2}, c);
	}
	if (m_zoom > LABEL_MIN_ZOOM) {
		const sf::Vector2i sp = m_window.mapCoordsToPixel({x * T, y * T - 14}, m_view);
		const std::string label =
		    std::format("{} -> {},{},{}", transitionTypeName(tr.type), tr.dest.x, tr.dest.y, tr.dest.z);
		ImGui::GetForegroundDrawList()->AddText(ImVec2(float(sp.x), float(sp.y)), imColor(c), label.c_str());
	}
}

void EditorApp::addStackDepth(const Tile& t, int x, int y)
{
	if (t.items().size() <= 1) {
		return;
	}
	const sf::Vector2i sp = m_window.mapCoordsToPixel({x * T + 2, y * T + T - 14}, m_view);
	ImGui::GetForegroundDrawList()->AddText(ImVec2(float(sp.x), float(sp.y)), IM_COL32(255, 255, 160, 255),
	                                        std::to_string(t.items().size()).c_str());
}

void EditorApp::addSpawnAndSelection(OverlayMesh& mesh)
{
	if (m_document.map.spawn.z == m_floor) {
		mesh.quad(m_document.map.spawn.x * T + 10, m_document.map.spawn.y * T + 10, 12, 12,
		          sf::Color(255, 255, 0, 220));
	}
	if (m_hasSelection) {
		const TileRange s = selectionRange();
		mesh.quad(s.x0 * T, s.y0 * T, (s.x1 - s.x0 + 1) * T, (s.y1 - s.y0 + 1) * T, sf::Color(80, 160, 255, 60));
	}
	if (m_selectedTile && m_selectedTile->z == m_floor) {
		mesh.frame(m_selectedTile->x * T, m_selectedTile->y * T, T, sf::Color(255, 200, 0));
	}
}

void EditorApp::addCursor(OverlayMesh& mesh)
{
	const auto p = mouseTile();
	if (!p || ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	if (m_tool == Tool::Brush) {
		drawBrushGhost(*p);
	}
	mesh.quad(p->x * T, p->y * T, T, T, sf::Color(255, 255, 255, 40));
}

// Semi-transparent preview of the brush item under the cursor.
void EditorApp::drawBrushGhost(const Position& p)
{
	const ItemType* type = m_types.get(m_brushItem);
	if (!type) {
		return;
	}
	sf::VertexArray ghost(sf::PrimitiveType::Triangles);
	m_atlas.appendItem(ghost, *type, {p.x * T, p.y * T}, 0, sf::Color(255, 255, 255, 140));
	m_window.draw(ghost, sf::RenderStates(m_atlas.sheet(type->sprite.sheet)));
}

} // namespace g2d
