// Map canvas: floors (same draw order as the game client) and editor overlays.
#include "EditorApp.h"

#include <algorithm>
#include <format>
#include <imgui.h>

namespace g2d {

namespace {

constexpr float TILE_SIZE = EDITOR_TILE;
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

ImU32 imColor(sf::Color color) { return IM_COL32(color.r, color.g, color.b, 255); }

sf::Color transitionColor(const Transition& transition, int floor)
{
	if (transition.destination.z != floor) {
		return {255, 220, 60, 220};
	}
	return {80, 200, 255, 220};
}

} // namespace

struct OverlayMesh
{
	sf::VertexArray quads{sf::PrimitiveType::Triangles};
	sf::VertexArray lines{sf::PrimitiveType::Lines};

	void quad(float x, float y, float width, float height, sf::Color color)
	{
		for (sf::Vector2f vertex : {sf::Vector2f{x, y},
		                            {x + width, y},
		                            {x + width, y + height},
		                            {x, y},
		                            {x + width, y + height},
		                            {x, y + height}}) {
			quads.append(sf::Vertex{vertex, color});
		}
	}

	void line(sf::Vector2f from, sf::Vector2f to, sf::Color color)
	{
		lines.append(sf::Vertex{from, color});
		lines.append(sf::Vertex{to, color});
	}

	void frame(float x, float y, float size, sf::Color color)
	{
		line({x, y}, {x + size, y}, color);
		line({x + size, y}, {x + size, y + size}, color);
		line({x + size, y + size}, {x, y + size}, color);
		line({x, y + size}, {x, y}, color);
	}
};

// Start phase of a non-synchronised animation: the editor keeps no state per item, so it derives a scattered but
// stable phase from the item's place (the game client draws a random one per instance).
static uint8_t editorAnimationPhase(int x, int y, int z, size_t stackIndex)
{
	uint32_t hash = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u ^
	                uint32_t(stackIndex) * 2654435761u;
	hash ^= hash >> 15;
	hash *= 2246822519u;
	hash ^= hash >> 13;
	return uint8_t(hash);
}

void EditorApp::drawCanvas()
{
	m_window.setView(m_view);
	const sf::FloatRect visibleArea(m_view.getCenter() - m_view.getSize() / 2.f, m_view.getSize());
	drawWorldBackground();
	m_animationTimers.update(m_animationClock.getElapsedTime().asMilliseconds());
	// neighbouring floors use the same perspective offset as the game client
	if (m_showLower && m_floor < MAX_Z) {
		drawFloor(m_floor + 1, -1, sf::Color(110, 110, 130, 255), visibleArea);
	}
	drawFloor(m_floor, 0, sf::Color::White, visibleArea);
	if (m_showUpper && m_floor > 0) {
		drawFloor(m_floor - 1, 1, sf::Color(255, 255, 255, 90), visibleArea);
	}
	drawOverlays(visibleArea);
}

// The world is unbounded: only the coordinate space (x, y >= 0) gets a background.
void EditorApp::drawWorldBackground()
{
	sf::RectangleShape world({float(MAX_COORDINATE + 1) * TILE_SIZE, float(MAX_COORDINATE + 1) * TILE_SIZE});
	world.setFillColor(sf::Color(40, 40, 48));
	m_window.draw(world);
}

// Tiles of the map inside the visible rectangle, widened by `margin` and shifted by the floor offset.
EditorApp::TileRange EditorApp::visibleRange(sf::FloatRect visibleArea, int margin, int offset) const
{
	TileRange range;
	range.minX = std::max(0, int(visibleArea.position.x / TILE_SIZE) - margin + offset);
	range.minY = std::max(0, int(visibleArea.position.y / TILE_SIZE) - margin + offset);
	range.maxX = std::min(MAX_COORDINATE, int((visibleArea.position.x + visibleArea.size.x) / TILE_SIZE) + 1 + offset);
	range.maxY = std::min(MAX_COORDINATE, int((visibleArea.position.y + visibleArea.size.y) / TILE_SIZE) + 1 + offset);
	return range;
}

// One pass in (y, x) order. Per tile: the item stack bottom -> top with elevation, then that tile's
// "top" items (lintels, roof edges), so a later tile's wall correctly covers an earlier tile's lintel.
void EditorApp::drawFloor(int z, int offset, sf::Color tint, sf::FloatRect visibleArea)
{
	const TileRange range = visibleRange(visibleArea, 1, offset);
	SpriteBatch batch(m_window);
	auto append = [&](const ItemType& type, sf::Vector2f position, uint8_t phase) {
		m_atlas.appendItem(batch.use(m_atlas.sheet(type.sprite.sheet)), type, position,
		                   m_animationTimers.frame(type.sprite, phase), tint);
	};
	for (int y = range.minY; y <= range.maxY; ++y) {
		for (int x = range.minX; x <= range.maxX; ++x) {
			const Tile* tile = m_document.map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)});
			if (!tile) {
				continue;
			}
			const sf::Vector2f base((x - offset) * TILE_SIZE, (y - offset) * TILE_SIZE);
			int elevation = 0;
			for (size_t index = 0; index < tile->items().size(); ++index) {
				const ItemType* type = m_types.get(tile->items()[index].typeId);
				if (!type || type->kind == ItemKind::Top) {
					continue;
				}
				append(*type, base - sf::Vector2f(float(elevation), float(elevation)),
				       editorAnimationPhase(x, y, z, index));
				elevation = std::min(MAX_ELEVATION, elevation + type->elevation);
			}
			for (size_t index = 0; index < tile->items().size(); ++index) {
				const ItemType* type = m_types.get(tile->items()[index].typeId);
				if (type && type->kind == ItemKind::Top) {
					append(*type, base, editorAnimationPhase(x, y, z, index));
				}
			}
		}
	}
}

// ------------------------------------------------------------------ overlays

void EditorApp::drawOverlays(sf::FloatRect visibleArea)
{
	const TileRange range = visibleRange(visibleArea, 0, 0);
	OverlayMesh mesh;
	if (m_showGrid && m_zoom > GRID_MIN_ZOOM) {
		addGrid(mesh, range);
	}
	addTileOverlays(mesh, range);
	addChunkOverlays(mesh, range);
	if (m_showMonsterSpawns) {
		addMonsterSpawns(mesh);
	}
	addSpawnAndSelection(mesh);
	addCursor(mesh);
	m_window.draw(mesh.quads);
	m_window.draw(mesh.lines);
}

void EditorApp::addGrid(OverlayMesh& mesh, const TileRange& range)
{
	const sf::Color gridColor(255, 255, 255, 25);
	for (int x = range.minX; x <= range.maxX + 1; ++x) {
		mesh.line({x * TILE_SIZE, range.minY * TILE_SIZE}, {x * TILE_SIZE, (range.maxY + 1) * TILE_SIZE}, gridColor);
	}
	for (int y = range.minY; y <= range.maxY + 1; ++y) {
		mesh.line({range.minX * TILE_SIZE, y * TILE_SIZE}, {(range.maxX + 1) * TILE_SIZE, y * TILE_SIZE}, gridColor);
	}
}

// Chunk borders (with the grid) and permanent chunks (always, tinted).
void EditorApp::addChunkOverlays(OverlayMesh& mesh, const TileRange& range)
{
	const sf::Color borderColor(120, 160, 255, 70), permanentFill(80, 140, 255, 28),
	    permanentBorder(110, 170, 255, 200);
	const int chunkSize = Map::CHUNK_SIZE;
	for (int chunkX = range.minX / chunkSize; chunkX <= range.maxX / chunkSize; ++chunkX) {
		for (int chunkY = range.minY / chunkSize; chunkY <= range.maxY / chunkSize; ++chunkY) {
			const float left = float(chunkX * chunkSize) * TILE_SIZE, top = float(chunkY * chunkSize) * TILE_SIZE,
			            size = float(chunkSize) * TILE_SIZE;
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

void EditorApp::addTileOverlays(OverlayMesh& mesh, const TileRange& range)
{
	for (int y = range.minY; y <= range.maxY; ++y) {
		for (int x = range.minX; x <= range.maxX; ++x) {
			const Tile* tile = m_document.map.getTile({uint16_t(x), uint16_t(y), uint8_t(m_floor)});
			if (!tile) {
				continue;
			}
			if (m_showCollision) {
				addCollision(mesh, *tile, x, y);
			}
			if (m_showTransitions) {
				addTransition(mesh, *tile, x, y);
			}
			if (m_showOrder && m_zoom > DEPTH_MIN_ZOOM) {
				addStackDepth(*tile, x, y);
			}
		}
	}
}

void EditorApp::addCollision(OverlayMesh& mesh, const Tile& tile, int x, int y)
{
	if (!tile.isWalkable(m_types)) {
		mesh.quad(x * TILE_SIZE, y * TILE_SIZE, TILE_SIZE, TILE_SIZE, sf::Color(255, 40, 40, 80));
	}
	if (tile.flags & TILE_PROTECTION_ZONE) {
		mesh.quad(x * TILE_SIZE + 4, y * TILE_SIZE + 4, TILE_SIZE - 8, TILE_SIZE - 8, sf::Color(60, 255, 60, 60));
	}
}

// Marker, a line to a destination on the same floor and a text label.
void EditorApp::addTransition(OverlayMesh& mesh, const Tile& tile, int x, int y)
{
	const Item* item = tile.transitionItem();
	if (!item) {
		return;
	}
	// ladders lead to a spot that follows from their own position
	Transition transition = *item->transition;
	const std::optional<Position> target = transitionTarget(transition, tile.position());
	transition.destination = target.value_or(tile.position());
	const sf::Color color = transitionColor(transition, m_floor);
	mesh.quad(x * TILE_SIZE + 2, y * TILE_SIZE + 2, 8, 8, color);
	if (target && transition.destination.z == m_floor) {
		mesh.line({x * TILE_SIZE + TILE_SIZE / 2, y * TILE_SIZE + TILE_SIZE / 2},
		          {transition.destination.x * TILE_SIZE + TILE_SIZE / 2,
		           transition.destination.y * TILE_SIZE + TILE_SIZE / 2},
		          color);
	}
	if (m_zoom > LABEL_MIN_ZOOM) {
		const sf::Vector2i screenPoint = m_window.mapCoordsToPixel({x * TILE_SIZE, y * TILE_SIZE - 14}, m_view);
		const std::string label =
		    target ? std::format("{} -> {},{},{}", transitionTypeName(transition.type), transition.destination.x,
		                         transition.destination.y, transition.destination.z)
		           : std::format("{} -> nowhere", transitionTypeName(transition.type));
		ImGui::GetBackgroundDrawList()->AddText(ImVec2(float(screenPoint.x), float(screenPoint.y)), imColor(color),
		                                        label.c_str());
	}
}

void EditorApp::addStackDepth(const Tile& tile, int x, int y)
{
	if (tile.items().size() <= 1) {
		return;
	}
	const sf::Vector2i screenPoint =
	    m_window.mapCoordsToPixel({x * TILE_SIZE + 2, y * TILE_SIZE + TILE_SIZE - 14}, m_view);
	ImGui::GetBackgroundDrawList()->AddText(ImVec2(float(screenPoint.x), float(screenPoint.y)),
	                                        IM_COL32(255, 255, 160, 255), std::to_string(tile.items().size()).c_str());
}

void EditorApp::addSpawnAndSelection(OverlayMesh& mesh)
{
	if (m_document.map.spawn.z == m_floor) {
		mesh.quad(m_document.map.spawn.x * TILE_SIZE + 10, m_document.map.spawn.y * TILE_SIZE + 10, 12, 12,
		          sf::Color(255, 255, 0, 220));
	}
	if (m_hasSelection) {
		const TileRange selection = selectionRange();
		mesh.quad(selection.minX * TILE_SIZE, selection.minY * TILE_SIZE,
		          (selection.maxX - selection.minX + 1) * TILE_SIZE, (selection.maxY - selection.minY + 1) * TILE_SIZE,
		          sf::Color(80, 160, 255, 60));
	}
	if (m_selectedTile && m_selectedTile->z == m_floor) {
		mesh.frame(m_selectedTile->x * TILE_SIZE, m_selectedTile->y * TILE_SIZE, TILE_SIZE, sf::Color(255, 200, 0));
	}
}

// Monster spawns of the current floor: area (2 * radius + 1 tiles wide), centre marker and the monster list.
void EditorApp::addMonsterSpawns(OverlayMesh& mesh)
{
	for (size_t i = 0; i < m_spawnFile.spawns.size(); ++i) {
		const MonsterSpawn& spawn = m_spawnFile.spawns[i];
		if (spawn.center.z != m_floor) {
			continue;
		}
		const bool selected = m_selectedSpawn == i;
		const sf::Color border = selected ? sf::Color(255, 220, 60, 230) : sf::Color(255, 90, 70, 170);
		const float left = float(int(spawn.center.x) - spawn.radius) * TILE_SIZE,
		            top = float(int(spawn.center.y) - spawn.radius) * TILE_SIZE,
		            size = float(2 * spawn.radius + 1) * TILE_SIZE;
		mesh.quad(left, top, size, size, selected ? sf::Color(255, 220, 60, 35) : sf::Color(255, 70, 50, 22));
		mesh.line({left, top}, {left + size, top}, border);
		mesh.line({left + size, top}, {left + size, top + size}, border);
		mesh.line({left + size, top + size}, {left, top + size}, border);
		mesh.line({left, top + size}, {left, top}, border);
		mesh.quad(spawn.center.x * TILE_SIZE + 8, spawn.center.y * TILE_SIZE + 8, TILE_SIZE - 16, TILE_SIZE - 16,
		          border);
		if (m_zoom > LABEL_MIN_ZOOM || selected) {
			std::string label;
			for (const MonsterSpawn::Monster& monster : spawn.monsters) {
				label += std::format("{}{} x{}", label.empty() ? "" : ", ", monster.name, monster.count);
			}
			const sf::Vector2i screenPoint =
			    m_window.mapCoordsToPixel({spawn.center.x * TILE_SIZE, spawn.center.y * TILE_SIZE + TILE_SIZE}, m_view);
			ImGui::GetBackgroundDrawList()->AddText(ImVec2(float(screenPoint.x), float(screenPoint.y)), imColor(border),
			                                        label.empty() ? "(no monsters)" : label.c_str());
		}
	}
}

void EditorApp::addCursor(OverlayMesh& mesh)
{
	const auto tilePosition = mouseTile();
	if (!tilePosition || ImGui::GetIO().WantCaptureMouse) {
		return;
	}
	if (m_tool == Tool::Brush) {
		drawBrushGhost(*tilePosition);
	}
	mesh.quad(tilePosition->x * TILE_SIZE, tilePosition->y * TILE_SIZE, TILE_SIZE, TILE_SIZE,
	          sf::Color(255, 255, 255, 40));
}

// Semi-transparent preview of the brush item under the cursor.
void EditorApp::drawBrushGhost(const Position& position)
{
	const ItemType* type = m_types.get(m_brushItem);
	if (!type) {
		return;
	}
	sf::VertexArray ghost(sf::PrimitiveType::Triangles);
	m_atlas.appendItem(ghost, *type, {position.x * TILE_SIZE, position.y * TILE_SIZE}, 0,
	                   sf::Color(255, 255, 255, 140));
	m_window.draw(ghost, sf::RenderStates(m_atlas.sheet(type->sprite.sheet)));
}

} // namespace g2d
