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

constexpr float TILE_SIZE = float(TILE_PIXELS);
const sf::Color LOWER_FLOOR_TINT(140, 140, 150);

bool isFlatLayer(ItemKind kind) { return kind == ItemKind::Ground || kind == ItemKind::Border; }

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

sf::Color animatedTextColor(TextColor color)
{
	switch (color) {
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
sf::Vector2f GameClient::creatureDrawPosition(const ClientCreature& creature, ClientClock::time_point now) const
{
	const float progress = creature.walkProgress(now);
	const sf::Vector2f to(float(creature.position.x + creature.position.z),
	                      float(creature.position.y + creature.position.z));
	if (progress >= 1.f) {
		return to;
	}
	const sf::Vector2f from(float(creature.from.x + creature.from.z), float(creature.from.y + creature.from.z));
	return from + (to - from) * progress;
}

float GameClient::spriteScale() const { return TILE_SIZE / float(m_atlas.tileSize); }

GameClient::FrameContext GameClient::makeFrameContext() const
{
	FrameContext frameContext;
	frameContext.now = ClientClock::now();
	frameContext.timeMilliseconds =
	    std::chrono::duration_cast<std::chrono::milliseconds>(frameContext.now - m_startTime).count();
	frameContext.viewerZ = m_world->center.z;
	frameContext.viewerOffset = {float(frameContext.viewerZ), float(frameContext.viewerZ)};
	frameContext.firstFloor = m_world->firstVisibleFloor();
	const FloorRange range = visibleFloors(frameContext.viewerZ);
	frameContext.deepestFloor = std::max(range.start, range.end);
	return frameContext;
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
	return std::max(0.25f, std::min(size.x / (VISIBLE_WIDTH * TILE_SIZE), size.y / (VISIBLE_HEIGHT * TILE_SIZE)));
}

// The game frame: the largest VISIBLE_W:VISIBLE_H rectangle that fits the game area, centred in it, in whole
// pixels. Only this part shows the map (like the game window of classic 2D MMOs); the rest stays covered.
sf::FloatRect GameClient::computeGameFrame() const
{
	const sf::FloatRect area = gameArea();
	const float zoom = fitZoom();
	const sf::Vector2f size(std::round(VISIBLE_WIDTH * TILE_SIZE * zoom),
	                        std::round(VISIBLE_HEIGHT * TILE_SIZE * zoom));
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

void GameClient::setupCamera(const FrameContext& frameContext)
{
	const ClientCreature* self = m_world->self();
	const Position center = m_world->center;
	const sf::Vector2f camera = self ? creatureDrawPosition(*self, frameContext.now) - frameContext.viewerOffset
	                                 : sf::Vector2f(float(center.x), float(center.y));
	m_viewZoom = debugMode() && m_debug.zoom > 0.f ? m_debug.zoom : fitZoom();
	m_gameFrame = computeGameFrame();
	// Snap the view's top-left corner to a whole screen pixel: the map then never sits at a sub-pixel
	// offset (no shimmering while walking, tile edges always land the same way).
	const sf::Vector2f frame = m_gameFrame.size;
	const sf::Vector2f cameraPixels = (camera + sf::Vector2f(0.5f, 0.5f)) * TILE_SIZE;
	const sf::Vector2f topLeft(std::round(cameraPixels.x * m_viewZoom - frame.x / 2.f) / m_viewZoom,
	                           std::round(cameraPixels.y * m_viewZoom - frame.y / 2.f) / m_viewZoom);
	m_worldView = sf::View(topLeft + frame / (2.f * m_viewZoom), frame / m_viewZoom);
	m_worldView.setViewport(frameScreenView().getViewport()); // draws only inside the game frame
	m_window.setView(m_worldView);
}

// Tiles grouped per floor and sorted in draw order (y, then x).
std::vector<GameClient::TileList> GameClient::tilesByFloor() const
{
	std::vector<TileList> floors(MAX_Z + 1);
	for (auto& [position, tile] : m_world->tiles()) {
		floors[position.z].push_back({position, &tile});
	}
	for (auto& floor : floors) {
		std::sort(floor.begin(), floor.end(), [](auto& first, auto& second) {
			return std::tie(first.first.y, first.first.x) < std::tie(second.first.y, second.first.x);
		});
	}
	return floors;
}

void GameClient::renderWorld()
{
	const FrameContext frameContext = makeFrameContext();
	m_animationTimers.update(frameContext.timeMilliseconds); // every animated object reads its group's frame
	setupCamera(frameContext);
	const auto floors = tilesByFloor();
	RenderBatch batch(m_window);
	for (int z = frameContext.deepestFloor; z >= frameContext.firstFloor; --z) {
		drawFloor(z, floors[z], frameContext, batch);
	}
	m_world->pruneEffects(frameContext.now);
	if (debugMode() && m_debug.collision) {
		drawCollisionOverlay();
	}
	m_window.setView(frameScreenView());
	drawCreatureOverlays(frameContext);
	drawAnimatedTexts(frameContext);
	m_window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(m_window.getSize()))));
	drawGameFrameBorder();
}

void GameClient::drawFloor(int z, const TileList& tiles, const FrameContext& frameContext, RenderBatch& batch)
{
	const float offset = float(frameContext.viewerZ - z);
	const sf::Color tint = z > frameContext.viewerZ ? LOWER_FLOOR_TINT : sf::Color::White;
	auto creatures = creaturesByTile(z, frameContext.now);
	drawGroundLayer(tiles, offset, tint, frameContext, batch);
	drawObjectLayer(tiles, creatures, offset, tint, frameContext, batch);
	drawEffects(z, offset, frameContext, batch);
	batch.flush();
}

// A walking creature overlaps both the tile it left and the one it enters. It is drawn with whichever of the
// two comes later in draw order (y, then x); otherwise objects of the later tile (walls, corpses) would be
// drawn over it while it walks north or west.
// A step from another floor (stairs, ladders, holes) starts at the screen spot of the tile it left, so that
// tile is taken as the tile of this floor at the same spot (floors are offset one tile up-left per level).
std::unordered_map<uint64_t, GameClient::CreatureList> GameClient::creaturesByTile(int z, ClientClock::time_point now)
{
	std::unordered_map<uint64_t, CreatureList> byTile;
	for (auto& [id, creature] : m_world->creatures()) {
		if (creature.position.z != z) {
			continue;
		}
		Position drawTile = creature.position;
		if (creature.walkProgress(now) < 1.f) {
			const Position& origin = creature.from;
			const int floorShift = int(origin.z) - z;
			const int originX = int(origin.x) + floorShift, originY = int(origin.y) + floorShift;
			if (originX >= 0 && originY >= 0 && std::tie(originY, originX) > std::tie(drawTile.y, drawTile.x)) {
				drawTile = Position{uint16_t(originX), uint16_t(originY), drawTile.z};
			}
		}
		byTile[drawTile.key()].push_back(&creature);
	}
	return byTile;
}

void GameClient::drawGroundLayer(const TileList& tiles, float offset, sf::Color tint, const FrameContext& frameContext,
                                 RenderBatch& batch)
{
	for (auto& [position, tile] : tiles) {
		const sf::Vector2f base((float(position.x) - offset) * TILE_SIZE, (float(position.y) - offset) * TILE_SIZE);
		for (auto& item : tile->items) {
			const ItemType* type = m_types.get(item.id);
			if (type && isFlatLayer(type->kind)) {
				m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type, base,
				                   m_animationTimers.frame(type->sprite, item.animationPhase), tint);
			}
		}
	}
}

void GameClient::drawObjectLayer(const TileList& tiles, std::unordered_map<uint64_t, CreatureList>& creatures,
                                 float offset, sf::Color tint, const FrameContext& frameContext, RenderBatch& batch)
{
	for (auto& [position, tile] : tiles) {
		const sf::Vector2f base((float(position.x) - offset) * TILE_SIZE, (float(position.y) - offset) * TILE_SIZE);
		const int elevation = drawTileObjects(*tile, base, tint, frameContext, batch);
		if (auto found = creatures.find(position.key()); found != creatures.end()) {
			drawCreatures(std::move(found->second), elevation, tint, frameContext, batch);
			creatures.erase(found);
		}
		drawTopItems(*tile, base, tint, frameContext, batch);
	}
	for (auto& [key, list] : creatures) { // creatures on tiles we have no data for
		drawCreatures(std::move(list), 0, tint, frameContext, batch);
	}
}

// Draws bottom/common items of a tile; returns the stack elevation creatures stand on.
int GameClient::drawTileObjects(const NetTile& tile, sf::Vector2f base, sf::Color tint,
                                const FrameContext& frameContext, RenderBatch& batch)
{
	int elevation = 0;
	for (auto& item : tile.items) {
		const ItemType* type = m_types.get(item.id);
		if (!type || isFlatLayer(type->kind) || type->kind == ItemKind::Top) {
			continue;
		}
		m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type,
		                   base - sf::Vector2f(float(elevation), float(elevation)),
		                   m_animationTimers.frame(type->sprite, item.animationPhase), tint);
		elevation = std::min(24, elevation + type->elevation);
	}
	return elevation;
}

void GameClient::drawTopItems(const NetTile& tile, sf::Vector2f base, sf::Color tint, const FrameContext& frameContext,
                              RenderBatch& batch)
{
	for (auto& item : tile.items) {
		const ItemType* type = m_types.get(item.id);
		if (type && type->kind == ItemKind::Top) {
			m_atlas.appendItem(batch.use(m_atlas.sheet(type->sprite.sheet)), *type, base,
			                   m_animationTimers.frame(type->sprite, item.animationPhase), tint);
		}
	}
}

void GameClient::drawCreatures(CreatureList list, int elevation, sf::Color tint, const FrameContext& frameContext,
                               RenderBatch& batch)
{
	std::sort(list.begin(), list.end(), [](auto* first, auto* second) { return first->info.id < second->info.id; });
	const float shift = float(elevation) + CREATURE_OFFSET;
	for (const ClientCreature* creature : list) {
		const OutfitType* outfit = m_assets.outfit(creature->info.outfit);
		if (!outfit) {
			outfit = m_assets.outfits().empty() ? nullptr : &m_assets.outfits().front();
		}
		if (!outfit) {
			continue;
		}
		// standing: first frame; walking: the other frames in turn
		const SpriteDefinition& sprite = outfit->sprite(int(creature->info.direction));
		const float progress = creature->walkProgress(frameContext.now);
		const int walkFrames = std::max(1, sprite.frameCount() - 1);
		const int frame = progress >= 1.f || sprite.frameCount() == 1
		                      ? 0
		                      : 1 + std::min(walkFrames - 1, int(progress * float(walkFrames)));
		// anchored at the creature's tile: bigger outfits grow up and to the left
		const sf::Vector2f position =
		    (creatureDrawPosition(*creature, frameContext.now) - frameContext.viewerOffset) * TILE_SIZE -
		    sf::Vector2f(shift, shift);
		m_atlas.appendSprite(batch.use(m_atlas.sheet(sprite.sheet)), sprite, frame, position, tint, spriteScale());
	}
}

void GameClient::drawEffects(int z, float offset, const FrameContext& frameContext, RenderBatch& batch)
{
	for (auto& shownEffect : m_world->effects) {
		const AnimationType* effect = m_assets.effect(shownEffect.id);
		if (!effect || shownEffect.position.z != z) {
			continue;
		}
		// one-shot: played once from the first frame, timed from the moment it appeared
		const int frame = int((frameContext.now - shownEffect.start) /
		                      std::chrono::milliseconds(effect->sprite.frameMilliseconds));
		if (frame >= effect->sprite.frameCount()) {
			continue;
		}
		const sf::Vector2f position((float(shownEffect.position.x) - offset) * TILE_SIZE,
		                            (float(shownEffect.position.y) - offset) * TILE_SIZE);
		m_atlas.appendSprite(batch.use(m_atlas.sheet(effect->sprite.sheet)), effect->sprite, frame, position,
		                     sf::Color::White, spriteScale());
	}
	drawMissiles(z, offset, frameContext, batch);
}

// Missiles fly in a straight line from tile centre to tile centre; the client picks the rotation from the
// flight direction and cycles the animation frames of the missile.
void GameClient::drawMissiles(int z, float offset, const FrameContext& frameContext, RenderBatch& batch)
{
	for (const ClientMissile& missile : m_world->missiles) {
		const AnimationType* type = m_assets.missile(missile.type);
		const sf::Texture* sheet = type ? m_atlas.sheet(type->sprite.sheet) : nullptr;
		if (!sheet || missile.from.z != z) {
			continue;
		}
		const auto elapsed = frameContext.now - missile.start;
		const float progress =
		    std::clamp(float(elapsed / std::chrono::duration<float, std::milli>(missile.flightTime())), 0.f, 1.f);
		const sf::Vector2f from(float(missile.from.x), float(missile.from.y));
		const sf::Vector2f to(float(missile.to.x), float(missile.to.y));
		const sf::Vector2f direction = to - from;
		const sf::Vector2f tile = from + direction * progress - sf::Vector2f(offset, offset);
		const float angle = std::atan2(direction.y, direction.x);
		const int frame = m_animationTimers.frame(type->sprite, missile.animationPhase);
		appendRotatedQuad(batch.use(sheet), (tile + sf::Vector2f(0.5f, 0.5f)) * TILE_SIZE,
		                  float(std::max(type->sprite.width, type->sprite.height)) * spriteScale(), angle,
		                  SpriteAtlas::frameRect(type->sprite, frame));
	}
}

// ------------------------------------------------------------------ debug overlay

sf::Color GameClient::collisionColor(const Position& position)
{
	for (auto& [id, creature] : m_world->creatures()) {
		if (creature.position == position && id != m_world->selfId) {
			return {255, 160, 0, 110};
		}
	}
	if (const NetTile* tile = m_world->tile(position)) {
		for (auto& item : tile->items) {
			if (item.flags & NET_ITEM_TRANSITION) {
				return {60, 120, 255, 130};
			}
		}
	}
	return m_world->isBlocked(position) ? sf::Color(255, 40, 40, 90) : sf::Color(40, 255, 40, 45);
}

void GameClient::drawCollisionOverlay()
{
	const Position center = m_world->center;
	sf::VertexArray quads(sf::PrimitiveType::Triangles);
	for (int x = std::max(0, int(center.x) - VIEW_LEFT); x <= int(center.x) + VIEW_RIGHT; ++x) {
		for (int y = std::max(0, int(center.y) - VIEW_TOP); y <= int(center.y) + VIEW_BOTTOM; ++y) {
			const sf::Color color = collisionColor({uint16_t(x), uint16_t(y), center.z});
			const float left = float(x) * TILE_SIZE + 1, top = float(y) * TILE_SIZE + 1, right = left + TILE_SIZE - 2,
			            bottom = top + TILE_SIZE - 2;
			for (sf::Vector2f vertex : {sf::Vector2f{left, top},
			                            {right, top},
			                            {right, bottom},
			                            {left, top},
			                            {right, bottom},
			                            {left, bottom}}) {
				quads.append(sf::Vertex{vertex, color});
			}
		}
	}
	m_window.draw(quads);
}

// ------------------------------------------------------------------ screen-space overlays

void GameClient::drawCreatureOverlays(const FrameContext& frameContext)
{
	for (auto& [id, creature] : m_world->creatures()) {
		const bool sameFloor = creature.position.z == frameContext.viewerZ;
		const bool visibleAbove =
		    creature.position.z < frameContext.viewerZ && creature.position.z >= frameContext.firstFloor;
		if (sameFloor || visibleAbove) {
			drawCreatureOverlay(creature, frameContext);
		}
	}
}

// Target frame, health bar, name and speech of one creature.
void GameClient::drawCreatureOverlay(const ClientCreature& creature, const FrameContext& frameContext)
{
	const OutfitType* outfit = m_assets.outfit(creature.info.outfit);
	const sf::Vector2f size = outfit ? sf::Vector2f(float(outfit->width()), float(outfit->height())) * spriteScale()
	                                 : sf::Vector2f(TILE_SIZE, TILE_SIZE);
	// top-left corner of the whole sprite, which extends up/left from the creature's tile
	const sf::Vector2f topLeft =
	    (creatureDrawPosition(creature, frameContext.now) - frameContext.viewerOffset) * TILE_SIZE -
	    sf::Vector2f(CREATURE_OFFSET, CREATURE_OFFSET) - (size - sf::Vector2f(TILE_SIZE, TILE_SIZE));
	const sf::Vector2i top = m_window.mapCoordsToPixel(topLeft + sf::Vector2f(size.x * 0.5f, 0.f), m_worldView);
	if (creature.info.id == m_world->attackTarget) {
		drawTargetFrame(m_window.mapCoordsToPixel(topLeft, m_worldView), size * m_viewZoom);
	}
	sf::Color color = nameColor(creature.info.type);
	if (creature.info.type != CreatureType::Npc) {
		const float health = float(creature.info.health) / 100.f;
		if (m_settings.showHealthBars) {
			drawHealthBar(top, health);
		}
		color = healthColor(health);
	}
	if (m_settings.showNames) {
		drawText(creature.info.name, {float(top.x), float(top.y) - 25.f}, 13, color, true);
	}
	if (!creature.speech.empty() && frameContext.now < creature.speechUntil) {
		drawText(creature.speech, {float(top.x), float(top.y) - 42.f}, 14, sf::Color(255, 240, 120), true);
	}
}

void GameClient::drawTargetFrame(sf::Vector2i corner, sf::Vector2f size)
{
	sf::RectangleShape frame({size.x - 2.f, size.y - 2.f});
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

void GameClient::drawAnimatedTexts(const FrameContext& frameContext)
{
	for (auto& text : m_world->texts) {
		const float age = std::chrono::duration<float>(frameContext.now - text.start).count();
		if (text.position.z != frameContext.viewerZ || age > 1.f) {
			continue;
		}
		const sf::Vector2i position = m_window.mapCoordsToPixel(
		    {(float(text.position.x) + 0.5f) * TILE_SIZE, float(text.position.y) * TILE_SIZE}, m_worldView);
		sf::Color color = animatedTextColor(text.color);
		color.a = uint8_t(255 * std::min(1.f, 2.f * (1.f - age)));
		drawText(text.text, {float(position.x), float(position.y) - 6.f - age * 30.f}, 15, color, true);
	}
	std::erase_if(m_world->texts, [&](auto& text) { return frameContext.now - text.start > std::chrono::seconds(1); });
}

} // namespace g2d
