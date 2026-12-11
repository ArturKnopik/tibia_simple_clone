// Keyboard / mouse handling, walking, targeting and the --script automation of the game client.
#include "GameClient.h"

#include <algorithm>
#include <cmath>

namespace g2d {

namespace {

constexpr float ZOOM_STEP = 0.25f;
constexpr float MIN_DEBUG_ZOOM = 0.5f;
constexpr float MAX_DEBUG_ZOOM = 4.f;

int chebyshev(const Position& from, const Position& to)
{
	return std::max(std::abs(int(from.x) - int(to.x)), std::abs(int(from.y) - int(to.y)));
}

} // namespace

void GameClient::handleEvent(const sf::Event& event)
{
	if (event.is<sf::Event::Closed>()) {
		m_window.close();
		return;
	}
	if (const auto* resize = event.getIf<sf::Event::Resized>()) {
		m_window.setView(sf::View(sf::FloatRect({0.f, 0.f}, {float(resize->size.x), float(resize->size.y)})));
		m_gui.setViewSize(sf::Vector2f(resize->size));
		return;
	}
	if (m_gui.handleEvent(event)) {
		return; // used by a widget (button, text box, window drag)
	}
	if (m_state == State::InGame) {
		handleGameInput(event);
	} else {
		handleLoginInput(event);
	}
}

// Keys the login widgets did not use.
void GameClient::handleLoginInput(const sf::Event& event)
{
	const auto* keyPress = event.getIf<sf::Event::KeyPressed>();
	if (!keyPress) {
		return;
	}
	if (keyPress->code == sf::Keyboard::Key::Escape) {
		m_window.close();
	} else if (keyPress->code == sf::Keyboard::Key::Enter && m_state == State::Login) {
		startLogin();
	}
}

// ------------------------------------------------------------------ in game

void GameClient::handleGameInput(const sf::Event& event)
{
	if (handleMouse(event)) {
		return;
	}
	if (const auto* keyPress = event.getIf<sf::Event::KeyPressed>()) {
		handleGameKey(keyPress->code);
	}
}

// Mouse events no widget used (see InputBindings): right button uses / attacks, left button drags world items,
// the wheel zooms (debug). Returns true when the event was a mouse event.
bool GameClient::handleMouse(const sf::Event& event)
{
	if (const auto* wheel = event.getIf<sf::Event::MouseWheelScrolled>()) {
		if (debugMode()) {
			changeZoom(wheel->delta > 0 ? ZOOM_STEP : -ZOOM_STEP);
		}
		return true;
	}
	if (const auto* moved = event.getIf<sf::Event::MouseMoved>()) {
		updateWorldDrag(moved->position);
		return true;
	}
	if (const auto* released = event.getIf<sf::Event::MouseButtonReleased>()) {
		if (actionForMouseButton(released->button) == InputAction::DragItem) {
			finishWorldDrag(released->position);
		}
		return true;
	}
	const auto* pressed = event.getIf<sf::Event::MouseButtonPressed>();
	if (!pressed) {
		return false;
	}
	if (!inGameFrame(pressed->position)) {
		return true; // the covered area around the game frame does nothing
	}
	switch (actionForMouseButton(pressed->button)) {
		case InputAction::UseOrAttack:
			useOrAttackAt(pressed->position);
			break;
		case InputAction::DragItem:
			beginWorldDrag(pressed->position);
			break;
		default:
			break;
	}
	return true;
}

// A monster under the cursor is attacked (a second click stops); anything else uses the tile.
void GameClient::useOrAttackAt(sf::Vector2i pixel)
{
	const ClientCreature* creature = creatureAt(pixel);
	if (creature && creature->info.type == CreatureType::Monster) {
		attack(creature->info.id == m_world->attackTarget ? 0 : creature->info.id);
	} else {
		useAt(pixel);
	}
}

void GameClient::sendChat(const std::string& text)
{
	if (text.empty() || !m_network) {
		return;
	}
	auto outgoingMessage = message(ClientOp::Say);
	outgoingMessage.addString(text);
	m_network->send(std::move(outgoingMessage));
}

// Debug zoom; starts from the automatic zoom.
void GameClient::changeZoom(float delta)
{
	const float current = m_debug.zoom > 0.f ? m_debug.zoom : m_viewZoom;
	DebugOptions debugOptions = m_debug;
	debugOptions.zoom =
	    std::clamp(std::round((current + delta) / ZOOM_STEP) * ZOOM_STEP, MIN_DEBUG_ZOOM, MAX_DEBUG_ZOOM);
	setDebugOptions(debugOptions);
}

void GameClient::logout()
{
	if (m_network && m_state == State::InGame) {
		m_network->send(message(ClientOp::Logout));
	}
}

// F2/F3, zoom and fullscreen exist only in debug mode.
void GameClient::handleDebugAction(InputAction action)
{
	DebugOptions debugOptions = m_debug;
	switch (action) {
		case InputAction::DebugStackView:
			debugOptions.stackView = !debugOptions.stackView;
			break;
		case InputAction::DebugCollision:
			debugOptions.collision = !debugOptions.collision;
			break;
		case InputAction::DebugZoomIn:
			changeZoom(ZOOM_STEP);
			return;
		case InputAction::DebugZoomOut:
			changeZoom(-ZOOM_STEP);
			return;
		case InputAction::DebugFullscreen: {
			ClientSettings settings = m_settings;
			settings.fullscreen = !settings.fullscreen;
			setSettings(settings);
			saveClientSettings();
			return;
		}
		default:
			return;
	}
	setDebugOptions(debugOptions);
}

void GameClient::handleGameKey(sf::Keyboard::Key key)
{
	const InputAction action = actionForKey(key);
	if (isDebugAction(action)) {
		if (debugMode()) {
			handleDebugAction(action);
		}
		return;
	}
	switch (action) {
		case InputAction::FocusChat:
			focusChat();
			break;
		case InputAction::ToggleSettings:
			toggleSettings();
			break;
		case InputAction::ToggleInventory:
			m_hud->inventory().toggle();
			break;
		case InputAction::UseInFront:
			useInFront();
			break;
		case InputAction::TargetNearest:
			targetNearest();
			break;
		case InputAction::Cancel:
			if (closeSettings()) {
				break;
			}
			if (m_world->attackTarget) {
				attack(0);
			} else {
				logout();
			}
			break;
		default:
			break;
	}
}

// Uses the tile the player faces, or the own tile when it holds something usable (ladder, action item).
void GameClient::useInFront()
{
	const ClientCreature* self = m_world->self();
	if (!self) {
		return;
	}
	Position target = self->position.moved(self->info.direction);
	if (const NetTile* own = m_world->tile(self->position)) {
		const bool usable = std::any_of(own->items.begin(), own->items.end(), [](const NetItem& item) {
			return (item.flags & (NET_ITEM_TRANSITION | NET_ITEM_ACTION)) != 0;
		});
		if (usable) {
			target = self->position;
		}
	}
	auto outgoingMessage = message(ClientOp::Use);
	outgoingMessage.addPosition(target);
	m_network->send(std::move(outgoingMessage));
}

Position GameClient::tileAt(sf::Vector2i pixel) const
{
	const sf::Vector2f worldPoint = m_window.mapPixelToCoords(pixel, m_worldView);
	return {uint16_t(std::clamp(std::floor(worldPoint.x / TILE_PIXELS), 0.f, float(MAX_COORDINATE))),
	        uint16_t(std::clamp(std::floor(worldPoint.y / TILE_PIXELS), 0.f, float(MAX_COORDINATE))),
	        m_world->center.z};
}

void GameClient::useAt(sf::Vector2i pixel)
{
	auto outgoingMessage = message(ClientOp::Use);
	outgoingMessage.addPosition(tileAt(pixel));
	m_network->send(std::move(outgoingMessage));
}

// ------------------------------------------------------------------ items (drag & drop, use)

void GameClient::sendMoveItem(const ItemLocation& from, const ItemLocation& to, uint16_t count)
{
	if (!m_network) {
		return;
	}
	auto outgoingMessage = message(ClientOp::MoveItem);
	writeItemLocation(outgoingMessage, from);
	writeItemLocation(outgoingMessage, to);
	outgoingMessage.add<uint16_t>(count);
	m_network->send(std::move(outgoingMessage));
}

void GameClient::useItem(const ItemLocation& location)
{
	if (!m_network) {
		return;
	}
	auto outgoingMessage = message(ClientOp::UseInventoryItem);
	writeItemLocation(outgoingMessage, location);
	m_network->send(std::move(outgoingMessage));
}

// A left press next to the player on a tile whose top-most movable item can be picked up.
void GameClient::beginWorldDrag(sf::Vector2i pixel)
{
	m_worldDrag.reset();
	const ClientCreature* self = m_world->self();
	const Position position = tileAt(pixel);
	const NetTile* tile = m_world->tile(position);
	if (!self || !tile || !self->position.isAdjacent(position)) {
		return;
	}
	for (auto reverseItem = tile->items.rbegin(); reverseItem != tile->items.rend(); ++reverseItem) {
		const ItemType* type = m_types.get(reverseItem->id);
		if (type && type->movable) {
			m_worldDrag = WorldItemDrag{position, reverseItem->id, reverseItem->count, pixel, false};
			return;
		}
	}
}

void GameClient::updateWorldDrag(sf::Vector2i pixel)
{
	if (!m_worldDrag || m_worldDrag->active) {
		return;
	}
	const sf::Vector2f travel(pixel - m_worldDrag->pressPixel);
	if (std::hypot(travel.x, travel.y) < gui::ItemSlot::DRAG_THRESHOLD * m_settings.hudScale) {
		return;
	}
	m_worldDrag->active = true;
	const gui::SlotItem item{m_worldDrag->itemId, m_worldDrag->count};
	m_gui.setDragPreview([this, item](const gui::DrawContext& context, sf::Vector2f mouse) {
		const sf::Vector2f size(ui::InventoryWindow::SLOT_SIZE, ui::InventoryWindow::SLOT_SIZE);
		gui::ItemSlot::drawItem(context, m_itemIconDrawer, item, sf::FloatRect(mouse - size / 2.f, size));
	});
}

// Dropped on an inventory or equipment slot: pick up / wear; on the world: move to that tile; on any other widget:
// nothing.
void GameClient::finishWorldDrag(sf::Vector2i pixel)
{
	if (!m_worldDrag) {
		return;
	}
	const WorldItemDrag drag = *m_worldDrag;
	m_worldDrag.reset();
	if (!drag.active) {
		return;
	}
	m_gui.clearDragPreview();
	const uint16_t count = ui::InventoryWindow::countFor(gui::dragAmountFromKeyboard(), drag.count);
	const ItemLocation source = ItemLocation::world(drag.from, drag.itemId);
	ItemLocation slot;
	if (const gui::Widget* widget = m_gui.widgetAt(pixel)) {
		if (m_hud->inventory().locationOf(widget, slot)) {
			sendMoveItem(source, slot, count); // into the inventory or onto the equipment
		}
		return;
	}
	if (!inGameFrame(pixel)) {
		return; // dropped on the covered area: cancelled
	}
	const Position target = tileAt(pixel);
	if (target != drag.from) {
		sendMoveItem(source, ItemLocation::world(target), count);
	}
}

// ------------------------------------------------------------------ walking

void GameClient::updateMovement()
{
	if (m_gui.focused() || !m_window.hasFocus()) { // typing into a text box
		return;
	}
	const std::optional<Direction> direction = pressedWalkDirection();
	if (!direction) {
		return;
	}
	const auto now = ClientClock::now();
	if (m_world->walkPending && now - m_world->walkSentAt < std::chrono::seconds(1)) {
		return;
	}
	const ClientCreature* self = m_world->self();
	if (!self || self->walkProgress(now) < 0.8f) {
		return;
	}
	sendWalk(*direction, isTurnModifierPressed());
}

void GameClient::sendWalk(Direction direction, bool turnOnly)
{
	auto outgoingMessage = message(turnOnly ? ClientOp::Turn : ClientOp::Walk);
	outgoingMessage.addByte(uint8_t(direction));
	m_network->send(std::move(outgoingMessage));
	m_world->walkPending = !turnOnly;
	m_world->walkSentAt = ClientClock::now();
}

// --script: one command every 350 ms (w/a/s/d walk, c collision overlay, k stack view, z zoom out, o settings).
void GameClient::runScript()
{
	const auto now = ClientClock::now();
	if (m_scriptPosition >= m_options.script.size() || now < m_nextScriptAt ||
	    now - m_enteredAt < std::chrono::seconds(1)) {
		return;
	}
	const char character = m_options.script[m_scriptPosition++];
	m_nextScriptAt = now + std::chrono::milliseconds(350);
	switch (character) {
		case 'w':
			sendWalk(Direction::North, false);
			break;
		case 's':
			sendWalk(Direction::South, false);
			break;
		case 'a':
			sendWalk(Direction::West, false);
			break;
		case 'd':
			sendWalk(Direction::East, false);
			break;
		case 'c':
			m_debug.collision = !m_debug.collision;
			break;
		case 'k':
			m_debug.stackView = !m_debug.stackView;
			break;
		case 'z':
			changeZoom(-2.f * ZOOM_STEP);
			break;
		case 'o':
			toggleSettings();
			break;
		default:
			break;
	}
}

// ------------------------------------------------------------------ targeting

const ClientCreature* GameClient::creatureAt(sf::Vector2i pixel) const
{
	const sf::Vector2f worldPoint = m_window.mapPixelToCoords(pixel, m_worldView) / float(TILE_PIXELS);
	const auto now = ClientClock::now();
	const float viewerZ = float(m_world->center.z);
	const sf::Vector2f shift =
	    sf::Vector2f(viewerZ, viewerZ) + sf::Vector2f(CREATURE_OFFSET, CREATURE_OFFSET) / float(TILE_PIXELS);
	const ClientCreature* best = nullptr;
	float bestY = -1e9f;
	for (auto& [id, creature] : m_world->creatures()) {
		if (id == m_world->selfId || creature.position.z != m_world->center.z) {
			continue;
		}
		const sf::Vector2f offset = creatureDrawPosition(creature, now) - shift;
		// bigger outfits extend up/left from the creature's tile
		const OutfitType* outfit = m_assets.outfit(creature.info.outfit);
		const float extentX = outfit ? float(outfit->width()) / float(m_atlas.tileSize) - 1.f : 0.f;
		const float extentY = outfit ? float(outfit->height()) / float(m_atlas.tileSize) - 1.f : 0.f;
		const bool inside = worldPoint.x >= offset.x - extentX - 0.1f && worldPoint.x <= offset.x + 1.1f &&
		                    worldPoint.y >= offset.y - extentY - 0.25f && worldPoint.y <= offset.y + 1.1f;
		if (inside && offset.y > bestY) { // the front-most creature wins
			best = &creature;
			bestY = offset.y;
		}
	}
	return best;
}

void GameClient::attack(uint32_t id)
{
	if (!m_network) {
		return;
	}
	m_world->attackTarget = id; // optimistic; the server confirms or clears it
	auto outgoingMessage = message(ClientOp::Attack);
	outgoingMessage.add<uint32_t>(id);
	m_network->send(std::move(outgoingMessage));
}

void GameClient::targetNearest()
{
	const ClientCreature* self = m_world->self();
	if (!self) {
		return;
	}
	const ClientCreature* best = nullptr;
	int bestDistance = 1000;
	for (auto& [id, creature] : m_world->creatures()) {
		if (creature.info.type != CreatureType::Monster || creature.position.z != self->position.z ||
		    id == m_world->attackTarget) {
			continue;
		}
		const int distance = chebyshev(creature.position, self->position);
		if (distance < bestDistance) {
			bestDistance = distance;
			best = &creature;
		}
	}
	if (best) {
		attack(best->info.id);
	} else if (!m_world->attackTarget) {
		m_world->addChat("No monsters in sight.", MessageType::Status);
	}
}

} // namespace g2d
