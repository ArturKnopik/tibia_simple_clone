// World rendering of the game client.
//
// Draw order (classic oblique 2D MMO): floors from the deepest visible one upwards; inside a floor
//   1. the flat ground layer (ground + borders) of every tile,
//   2. tile by tile in row order (y, then x): objects (bottom/common), creatures standing there,
//      then the tile's top items (lintels, roofs, canopies).
// Objects only reach up/left of their tile, so anything drawn later (south/east) correctly covers them.
#include "GameClient.h"
#include "ui/SidePanel.h"

#include <algorithm>
#include <cmath>

namespace g2d {

namespace {

constexpr float T = float(TILE_PX);
const sf::Color LOWER_FLOOR_TINT(140, 140, 150);

bool isFlatLayer(ItemKind k) { return k == ItemKind::Ground || k == ItemKind::Border; }

// A textured quad of `size` centred on `center`, rotated by `angle` radians (missiles).
void appendRotatedQuad(sf::VertexArray& vertices, sf::Vector2f center, float size, float angle, sf::IntRect source)
{
	const float cosine = std::cos(angle), sine = std::sin(angle), half = size / 2.f;
	auto corner = [&](float x, float y) { return center + sf::Vector2f(x * cosine - y * sine, x * sine + y * cosine); };
	const sf::Vector2f left(float(source.position.x), float(source.position.y));
	const sf::Vector2f right = left + sf::Vector2f(float(source.size.x), float(source.size.y));
	const sf::Vertex topLeft{corner(-half, -half), sf::Color::White, left};
	const sf::Vertex topRight{corner(half, -half), sf::Color::White, {right.x, left.y}};
	const sf::Vertex bottomRight{corner(half, half), sf::Color::White, right};
	const sf::Vertex bottomLeft{corner(-half, half), sf::Color::White, {left.x, right.y}};
	for (const sf::Vertex& vertex : {topLeft, topRight, bottomRight, topLeft, bottomRight, bottomLeft}) {
		vertices.append(vertex);
	}
}

sf::Color healthColor(float health)
{
	if (health > 0.6f) {
		return {40, 200, 40};
	}
	if (health > 0.3f) {
		return {220, 200, 30};
	}
	if (health > 0.1f) {
		return {230, 110, 20};
	}
	return {200, 20, 20};
}

sf::Color animatedTextColor(TextColor c)
{
	switch (c) {
		case TextColor::Damage:
		case TextColor::PlayerDamage:
			return {230, 40, 40};
		case TextColor::Heal:
			return {60, 230, 60};
		case TextColor::Experience:
			return {255, 255, 255};
		case TextColor::Miss:
			break;
	}
	return {180, 180, 180};
}

sf::Color nameColor(CreatureType type)
{
	switch (type) {
		case CreatureType::Npc:
			return {120, 220, 255};
		case CreatureType::Monster:
			return {240, 200, 140};
		case CreatureType::Player:
			break;
	}
	return {120, 255, 120};
}

} // namespace

sf::VertexArray& RenderBatch::use(const sf::Texture* texture)
{
	if (texture != m_texture) {
		flush();
		m_texture = texture;
	}
	return m_vertices;
}

void RenderBatch::flush()
{
	if (m_vertices.getVertexCount() && m_texture) {
		m_target.draw(m_vertices, sf::RenderStates(m_texture));
	}
	m_vertices.clear();
}

void GameClient::render()
{
	m_window.clear(sf::Color(12, 12, 16));
	const bool inGame = m_state == State::InGame && m_world->hasMap;
	if (inGame) {
		renderWorld();
	}
	syncUi(inGame);
	m_gui.draw(m_window);
	if (inGame && debugMode() && m_debug.stackView) {
		drawStackInspector();
	}
	m_window.display();
	++m_frames;
	if (m_fpsClock.getElapsedTime().asSeconds() >= 1.f) {
		m_framesPerSecond = float(m_frames) / m_fpsClock.restart().asSeconds();
		m_frames = 0;
	}
}

// Floor-adjusted tile coordinates: (x + z, y + z). Subtracting the viewer floor gives the draw position,
// so a walk that changes floor (stairs, holes) interpolates smoothly with the perspective offset.
sf::Vector2f GameClient::creatureDrawPos(const ClientCreature& c, ClientClock::time_point now) const
{
	const float t = c.walkProgress(now);
	const sf::Vector2f to(float(c.pos.x + c.pos.z), float(c.pos.y + c.pos.z));
	if (t >= 1.f) {
		return to;
	}
	const sf::Vector2f from(float(c.from.x + c.from.z), float(c.from.y + c.from.z));
	return from + (to - from) * t;
}

GameClient::FrameContext GameClient::makeFrameContext() const
{
	FrameContext f;
	f.now = ClientClock::now();
	f.timeMs = std::chrono::duration_cast<std::chrono::milliseconds>(f.now - m_startTime).count();
	f.viewerZ = m_world->center.z;
	f.viewerOffset = {float(f.viewerZ), float(f.viewerZ)};
	f.firstFloor = m_world->firstVisibleFloor();
	const FloorRange range = visibleFloors(f.viewerZ);
	f.deepestFloor = std::max(range.start, range.end);
	return f;
}

// Window area left of the side panel (whose width follows the HUD scale), in pixels.
sf::FloatRect GameClient::gameArea() const
{
	const sf::Vector2f screen(m_window.getSize());
	const float panel = std::round(ui::SidePanel::WIDTH * m_gui.scale());
	return {{0.f, 0.f}, {std::max(1.f, screen.x - panel), screen.y}};
}

// The whole visible area (VISIBLE_W x VISIBLE_H tiles) fits into the game area; larger windows show bigger
// tiles, not more of the map (the server only sends that area).
float GameClient::fitZoom() const
{
	const sf::Vector2f size = gameArea().size;
	return std::max(0.25f, std::min(size.x / (VISIBLE_W * T), size.y / (VISIBLE_H * T)));
}

// The game frame: the largest VISIBLE_W:VISIBLE_H rectangle that fits the game area, centred in it, in whole
// pixels. Only this part shows the map (like the game window of classic 2D MMOs); the rest stays covered.
sf::FloatRect GameClient::computeGameFrame() const
{
	const sf::FloatRect area = gameArea();
	const float zoom = fitZoom();
	const sf::Vector2f size(std::round(VISIBLE_W * T * zoom), std::round(VISIBLE_H * T * zoom));
	const sf::Vector2f offset(std::round((area.size.x - size.x) / 2.f), std::round((area.size.y - size.y) / 2.f));
	return {area.position + offset, size};
}

bool GameClient::inGameFrame(sf::Vector2i pixel) const { return m_gameFrame.contains(sf::Vector2f(pixel)); }

// Window-pixel coordinates, but clipped to the game frame (overlays such as names stay inside it).
sf::View GameClient::frameScreenView() const
{
	const sf::Vector2f screen(m_window.getSize());
	sf::View view(m_gameFrame);
	view.setViewport({{m_gameFrame.position.x / screen.x, m_gameFrame.position.y / screen.y},
	                  {m_gameFrame.size.x / screen.x, m_gameFrame.size.y / screen.y}});
	return view;
}

void GameClient::drawGameFrameBorder()
{
	sf::RectangleShape border(m_gameFrame.size);
	border.setPosition(m_gameFrame.position);
	border.setFillColor(sf::Color::Transparent);
	border.setOutlineColor(sf::Color(70, 64, 54));
	border.setOutlineThickness(1.f); // drawn outside the frame, over the covered area
	m_window.draw(border);
}

void GameClient::setupCamera(const FrameContext& f)
{
	const ClientCreature* self = m_world->self();
	const Position center = m_world->center;
	const sf::Vector2f cam =
	    self ? creatureDrawPos(*self, f.now) - f.viewerOffset : sf::Vector2f(float(center.x), float(center.y));
	m_viewZoom = debugMode() && m_debug.zoom > 0.f ? m_debug.zoom : fitZoom();
	m_gameFrame = computeGameFrame();
	// Snap the view's top-left corner to a whole screen pixel: the map then never sits at a sub-pixel
	// offset (no shimmering while walking, tile edges always land the same way).
	const sf::Vector2f frame = m_gameFrame.size;
	const sf::Vector2f camPx = (cam + sf::Vector2f(0.5f, 0.5f)) * T;
	const sf::Vector2f topLeft(std::round(camPx.x * m_viewZoom - frame.x / 2.f) / m_viewZoom,
	                           std::round(camPx.y * m_viewZoom - frame.y / 2.f) / m_viewZoom);
	m_worldView = sf::View(topLeft + frame / (2.f * m_viewZoom), frame / m_viewZoom);
	m_worldView.setViewport(frameScreenView().getViewport()); // draws only inside the game frame
	m_window.setView(m_worldView);
}

// Tiles grouped per floor and sorted in draw order (y, then x).
std::vector<GameClient::TileList> GameClient::tilesByFloor() const
{
	std::vector<TileList> floors(MAX_Z + 1);
	for (auto& [p, t] : m_world->tiles()) {
		floors[p.z].push_back({p, &t});
	}
	for (auto& f : floors) {
		std::sort(f.begin(), f.end(),
		          [](auto& a, auto& b) { return std::tie(a.first.y, a.first.x) < std::tie(b.first.y, b.first.x); });
	}
	return floors;
}

void GameClient::renderWorld()
{
	const FrameContext f = makeFrameContext();
	setupCamera(f);
	const auto floors = tilesByFloor();
	RenderBatch batch(m_window);
	for (int z = f.deepestFloor; z >= f.firstFloor; --z) {
		drawFloor(z, floors[z], f, batch);
	}
	m_world->pruneEffects(f.now);
	if (debugMode() && m_debug.collision) {
		drawCollisionOverlay();
	}
	m_window.setView(frameScreenView());
	drawCreatureOverlays(f);
	drawAnimatedTexts(f);
	m_window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(m_window.getSize()))));
	drawGameFrameBorder();
}

void GameClient::drawFloor(int z, const TileList& tiles, const FrameContext& f, RenderBatch& batch)
{
	const float offset = float(f.viewerZ - z);
	const sf::Color tint = z > f.viewerZ ? LOWER_FLOOR_TINT : sf::Color::White;
	auto creatures = creaturesByTile(z);
	drawGroundLayer(tiles, offset, tint, f, batch);
	drawObjectLayer(tiles, creatures, offset, tint, f, batch);
	drawEffects(z, offset, f, batch);
	batch.flush();
}

std::unordered_map<uint64_t, GameClient::CreatureList> GameClient::creaturesByTile(int z)
{
	std::unordered_map<uint64_t, CreatureList> byTile;
	for (auto& [id, c] : m_world->creatures()) {
		if (c.pos.z == z) {
			byTile[c.pos.key()].push_back(&c);
		}
	}
	return byTile;
}

void GameClient::drawGroundLayer(const TileList& tiles, float offset, sf::Color tint, const FrameContext& f,
                                 RenderBatch& batch)
{
	for (auto& [p, tile] : tiles) {
		const sf::Vector2f base((float(p.x) - offset) * T, (float(p.y) - offset) * T);
		for (auto& it : tile->items) {
			const ItemType* type = m_types.get(it.id);
			if (type && isFlatLayer(type->kind)) {
				m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type, base, f.timeMs, tint);
			}
		}
	}
}

void GameClient::drawObjectLayer(const TileList& tiles, std::unordered_map<uint64_t, CreatureList>& creatures,
                                 float offset, sf::Color tint, const FrameContext& f, RenderBatch& batch)
{
	for (auto& [p, tile] : tiles) {
		const sf::Vector2f base((float(p.x) - offset) * T, (float(p.y) - offset) * T);
		const int elevation = drawTileObjects(*tile, base, tint, f, batch);
		if (auto it = creatures.find(p.key()); it != creatures.end()) {
			drawCreatures(std::move(it->second), elevation, tint, f, batch);
			creatures.erase(it);
		}
		drawTopItems(*tile, base, tint, f, batch);
	}
	for (auto& [key, list] : creatures) { // creatures on tiles we have no data for
		drawCreatures(std::move(list), 0, tint, f, batch);
	}
}

// Draws bottom/common items of a tile; returns the stack elevation creatures stand on.
int GameClient::drawTileObjects(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& f,
                                RenderBatch& batch)
{
	int elevation = 0;
	for (auto& it : tile.items) {
		const ItemType* type = m_types.get(it.id);
		if (!type || isFlatLayer(type->kind) || type->kind == ItemKind::Top) {
			continue;
		}
		m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type,
		                   base - sf::Vector2f(float(elevation), float(elevation)), f.timeMs, tint);
		elevation = std::min(24, elevation + type->elevation);
	}
	return elevation;
}

void GameClient::drawTopItems(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& f,
                              RenderBatch& batch)
{
	for (auto& it : tile.items) {
		const ItemType* type = m_types.get(it.id);
		if (type && type->kind == ItemKind::Top) {
			m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type, base, f.timeMs, tint);
		}
	}
}

void GameClient::drawCreatures(CreatureList list, int elevation, sf::Color tint, const FrameContext& f,
                               RenderBatch& batch)
{
	std::sort(list.begin(), list.end(), [](auto* a, auto* b) { return a->info.id < b->info.id; });
	const float shift = float(elevation) + CREATURE_OFFSET;
	for (const ClientCreature* c : list) {
		const OutfitType* outfit = m_assets.outfit(c->info.outfit);
		if (!outfit) {
			outfit = m_assets.outfits().empty() ? nullptr : &m_assets.outfits().front();
		}
		if (!outfit) {
			continue;
		}
		// standing: first frame; walking: the other frames in turn
		const float progress = c->walkProgress(f.now);
		const int walkFrames = std::max(1, outfit->frames - 1);
		const int frame = progress >= 1.f ? 0 : 1 + std::min(walkFrames - 1, int(progress * float(walkFrames)));
		const int cell = outfit->cell(int(c->info.dir), frame);
		const sf::Vector2f pos = (creatureDrawPos(*c, f.now) - f.viewerOffset) * T - sf::Vector2f(shift, shift);
		SpriteAtlas::appendQuad(batch.use(m_atlas.sheet(outfit->sheet)), sf::FloatRect(pos, {T, T}),
		                        m_atlas.cellRect(outfit->sheet, cell), tint);
	}
}

void GameClient::drawEffects(int z, float offset, const FrameContext& f, RenderBatch& batch)
{
	for (auto& fx : m_world->effects) {
		const AnimationType* effect = m_assets.effect(fx.id);
		const int frame = effect ? int((f.now - fx.start) / std::chrono::milliseconds(effect->frameMs)) : 0;
		if (!effect || fx.pos.z != z || frame >= effect->frames) {
			continue;
		}
		const sf::Vector2f pos((float(fx.pos.x) - offset) * T, (float(fx.pos.y) - offset) * T);
		SpriteAtlas::appendQuad(batch.use(m_atlas.sheet(effect->sheet)), sf::FloatRect(pos, {T, T}),
		                        m_atlas.cellRect(effect->sheet, effect->index + frame), sf::Color::White);
	}
	drawMissiles(z, offset, f, batch);
}

// Missiles fly in a straight line from tile centre to tile centre; the client picks the rotation from the
// flight direction and cycles the animation frames of the missile.
void GameClient::drawMissiles(int z, float offset, const FrameContext& f, RenderBatch& batch)
{
	for (const ClientMissile& missile : m_world->missiles) {
		const AnimationType* type = m_assets.missile(missile.type);
		const sf::Texture* sheet = type ? m_atlas.sheet(type->sheet) : nullptr;
		if (!sheet || missile.from.z != z) {
			continue;
		}
		const auto elapsed = f.now - missile.start;
		const float progress =
		    std::clamp(float(elapsed / std::chrono::duration<float, std::milli>(missile.flightTime())), 0.f, 1.f);
		const sf::Vector2f from(float(missile.from.x), float(missile.from.y));
		const sf::Vector2f to(float(missile.to.x), float(missile.to.y));
		const sf::Vector2f direction = to - from;
		const sf::Vector2f tile = from + direction * progress - sf::Vector2f(offset, offset);
		const float angle = std::atan2(direction.y, direction.x);
		const int frame = int((elapsed / std::chrono::milliseconds(type->frameMs)) % type->frames);
		appendRotatedQuad(batch.use(sheet), (tile + sf::Vector2f(0.5f, 0.5f)) * T, T, angle,
		                  m_atlas.cellRect(type->sheet, type->index + frame));
	}
}

// ------------------------------------------------------------------ debug overlay

sf::Color GameClient::collisionColor(const Position& p)
{
	for (auto& [id, c] : m_world->creatures()) {
		if (c.pos == p && id != m_world->selfId) {
			return {255, 160, 0, 110};
		}
	}
	if (const NetTile* t = m_world->tile(p)) {
		for (auto& it : t->items) {
			if (it.flags & NET_ITEM_TRANSITION) {
				return {60, 120, 255, 130};
			}
		}
	}
	return m_world->isBlocked(p) ? sf::Color(255, 40, 40, 90) : sf::Color(40, 255, 40, 45);
}

void GameClient::drawCollisionOverlay()
{
	const Position center = m_world->center;
	sf::VertexArray quads(sf::PrimitiveType::Triangles);
	for (int x = std::max(0, int(center.x) - VIEW_LEFT); x <= int(center.x) + VIEW_RIGHT; ++x) {
		for (int y = std::max(0, int(center.y) - VIEW_TOP); y <= int(center.y) + VIEW_BOTTOM; ++y) {
			const sf::Color col = collisionColor({uint16_t(x), uint16_t(y), center.z});
			const float l = float(x) * T + 1, t = float(y) * T + 1, r = l + T - 2, b = t + T - 2;
			for (sf::Vector2f v : {sf::Vector2f{l, t}, {r, t}, {r, b}, {l, t}, {r, b}, {l, b}}) {
				quads.append(sf::Vertex{v, col});
			}
		}
	}
	m_window.draw(quads);
}

// ------------------------------------------------------------------ screen-space overlays

void GameClient::drawCreatureOverlays(const FrameContext& f)
{
	for (auto& [id, c] : m_world->creatures()) {
		const bool sameFloor = c.pos.z == f.viewerZ;
		const bool visibleAbove = c.pos.z < f.viewerZ && c.pos.z >= f.firstFloor;
		if (sameFloor || visibleAbove) {
			drawCreatureOverlay(c, f);
		}
	}
}

// Target frame, health bar, name and speech of one creature.
void GameClient::drawCreatureOverlay(const ClientCreature& c, const FrameContext& f)
{
	const sf::Vector2f topLeft =
	    (creatureDrawPos(c, f.now) - f.viewerOffset) * T - sf::Vector2f(CREATURE_OFFSET, CREATURE_OFFSET);
	const sf::Vector2i top = m_window.mapCoordsToPixel(topLeft + sf::Vector2f(T * 0.5f, 0.f), m_worldView);
	if (c.info.id == m_world->attackTarget) {
		drawTargetFrame(m_window.mapCoordsToPixel(topLeft, m_worldView));
	}
	sf::Color color = nameColor(c.info.type);
	if (c.info.type != CreatureType::Npc) {
		const float health = float(c.info.health) / 100.f;
		if (m_settings.showHealthBars) {
			drawHealthBar(top, health);
		}
		color = healthColor(health);
	}
	if (m_settings.showNames) {
		drawText(c.info.name, {float(top.x), float(top.y) - 25.f}, 13, color, true);
	}
	if (!c.speech.empty() && f.now < c.speechUntil) {
		drawText(c.speech, {float(top.x), float(top.y) - 42.f}, 14, sf::Color(255, 240, 120), true);
	}
}

void GameClient::drawTargetFrame(sf::Vector2i corner)
{
	sf::RectangleShape frame({T * m_viewZoom - 2.f, T * m_viewZoom - 2.f});
	frame.setPosition({float(corner.x) + 1.f, float(corner.y) + 1.f});
	frame.setFillColor(sf::Color::Transparent);
	frame.setOutlineColor(sf::Color(230, 30, 30));
	frame.setOutlineThickness(2.f);
	m_window.draw(frame);
}

void GameClient::drawHealthBar(sf::Vector2i top, float health)
{
	sf::RectangleShape background({28.f, 5.f});
	background.setPosition({float(top.x) - 14.f, float(top.y) - 8.f});
	background.setFillColor(sf::Color::Black);
	m_window.draw(background);
	sf::RectangleShape bar({26.f * health, 3.f});
	bar.setPosition({float(top.x) - 13.f, float(top.y) - 7.f});
	bar.setFillColor(healthColor(health));
	m_window.draw(bar);
}

void GameClient::drawAnimatedTexts(const FrameContext& f)
{
	for (auto& t : m_world->texts) {
		const float age = std::chrono::duration<float>(f.now - t.start).count();
		if (t.pos.z != f.viewerZ || age > 1.f) {
			continue;
		}
		const sf::Vector2i pos =
		    m_window.mapCoordsToPixel({(float(t.pos.x) + 0.5f) * T, float(t.pos.y) * T}, m_worldView);
		sf::Color color = animatedTextColor(t.color);
		color.a = uint8_t(255 * std::min(1.f, 2.f * (1.f - age)));
		drawText(t.text, {float(pos.x), float(pos.y) - 6.f - age * 30.f}, 15, color, true);
	}
	std::erase_if(m_world->texts, [&](auto& t) { return f.now - t.start > std::chrono::seconds(1); });
}

} // namespace g2d
