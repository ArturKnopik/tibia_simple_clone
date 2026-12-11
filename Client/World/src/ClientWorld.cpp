#include "ClientWorld.h"

#include "Sprite/AnimationTimers.h"

#include <algorithm>
#include <cmath>

namespace g2d {

namespace {

constexpr size_t MAX_CHAT_LINES = 8;
constexpr size_t MAX_ANIMATED_TEXTS = 64;
constexpr size_t MAX_MISSILES = 64;
constexpr auto SPEECH_DURATION = std::chrono::seconds(4);

Direction readDirection(NetworkMessage& incomingMessage)
{
	const uint8_t directionValue = incomingMessage.getByte();
	if (!isValidDirection(directionValue)) {
		throw ProtocolError("bad direction");
	}
	return static_cast<Direction>(directionValue);
}

} // namespace

void ClientWorld::addChat(std::string text, MessageType type)
{
	chat.push_back({std::move(text), type, ClientClock::now()});
	++chatSerial;
	while (chat.size() > MAX_CHAT_LINES) {
		chat.pop_front();
	}
}

const CreatureInfo& ClientWorld::learnCreature(const NetCreature& creature)
{
	if (creature.known) {
		auto knownEntry = m_known.find(creature.info.id);
		if (knownEntry == m_known.end()) {
			throw ProtocolError("creature not known");
		}
		CreatureInfo& info = knownEntry->second; // name and type stay; the rest may have changed
		info.outfit = creature.info.outfit;
		info.direction = creature.info.direction;
		info.stepMilliseconds = creature.info.stepMilliseconds;
		info.health = creature.info.health;
		return info;
	}
	if (creature.forget) {
		if (creature.forget == selfId || !m_known.erase(creature.forget)) {
			throw ProtocolError("bad creature to forget");
		}
		m_creatures.erase(creature.forget);
	}
	CreatureInfo& info = m_known[creature.info.id] = creature.info;
	if (m_known.size() > MAX_KNOWN_CREATURES) {
		throw ProtocolError("too many known creatures");
	}
	return info;
}

void ClientWorld::placeCreature(const NetCreature& creature, const Position& position)
{
	const CreatureInfo& info = learnCreature(creature);
	auto [placedEntry, inserted] = m_creatures.try_emplace(info.id);
	ClientCreature& placed = placedEntry->second;
	placed.info = info;
	if (inserted || placed.position != position) { // keep a running walk animation when the position is unchanged
		placed.position = placed.from = position;
		placed.walkMilliseconds = 0;
	}
}

void ClientWorld::setTile(const Position& position, NetTile&& tile)
{
	for (auto& creature : tile.creatures) {
		placeCreature(creature, position);
	}
	tile.creatures.clear();
	assignAnimationPhases(position, tile);
	if (tile.items.empty() && tile.tileFlags == 0) {
		m_tiles.erase(position);
	} else {
		m_tiles[position] = std::move(tile);
	}
	++tilesReceived;
}

// Items of a non-synchronised animation start at a random frame. An item that was already on the tile (same type at
// the same stack position) keeps its phase, so a tile update does not make running animations jump.
void ClientWorld::assignAnimationPhases(const Position& position, NetTile& tile) const
{
	const NetTile* previous = this->tile(position);
	for (size_t index = 0; index < tile.items.size(); ++index) {
		NetItem& item = tile.items[index];
		const ItemType* type = m_types.get(item.id);
		if (!type || !type->sprite.isAnimated() || type->sprite.isSynchronised) {
			continue;
		}
		if (previous && index < previous->items.size() && previous->items[index].id == item.id) {
			item.animationPhase = previous->items[index].animationPhase;
		} else {
			item.animationPhase = randomAnimationPhase();
		}
	}
}

void ClientWorld::readArea(NetworkMessage& incomingMessage, int originX, int originY, int areaWidth, int areaHeight)
{
	decodeArea(incomingMessage, originX, originY, center.z, areaWidth, areaHeight,
	           [&](const Position& position, NetTile&& tile) { setTile(position, std::move(tile)); });
}

void ClientWorld::purgeOutOfView()
{
	std::erase_if(m_tiles, [&](auto& tileEntry) { return !canSee(center, tileEntry.first); });
	std::erase_if(m_creatures, [&](auto& creatureEntry) {
		return creatureEntry.first != selfId && !canSee(center, creatureEntry.second.position);
	});
}

void ClientWorld::clearWorld()
{
	m_tiles.clear();
	std::erase_if(m_creatures, [&](auto& creatureEntry) { return creatureEntry.first != selfId; });
}

bool ClientWorld::isBlocked(const Position& position) const
{
	const NetTile* netTile = tile(position);
	if (!netTile || netTile->items.empty()) {
		return true;
	}
	const ItemType* ground = m_types.get(netTile->items.front().id);
	if (!ground || ground->kind != ItemKind::Ground) {
		return true;
	}
	const bool blockingItem = std::any_of(netTile->items.begin(), netTile->items.end(), [&](const NetItem& item) {
		const ItemType* type = m_types.get(item.id);
		return type && type->blocking;
	});
	return blockingItem || (netTile->tileFlags & 4) != 0;
}

int ClientWorld::firstVisibleFloor() const
{
	// Hide upper floors that cover the player (roofs, upper storeys).
	const int first = center.z > SURFACE_Z ? std::max(0, int(center.z) - 2) : 0;
	for (int z = int(center.z) - 1; z >= first; --z) {
		const int offset = int(center.z) - z;
		const NetTile* netTile = tile({uint16_t(center.x + offset), uint16_t(center.y + offset), uint8_t(z)});
		if (netTile && !netTile->items.empty()) {
			return z + 1;
		}
	}
	return first;
}

// ------------------------------------------------------------------ message dispatch

bool ClientWorld::handle(ServerOp operation, NetworkMessage& incomingMessage)
{
	switch (operation) {
		case ServerOp::MapDescription:
		case ServerOp::FloorChange:
			onFullMap(incomingMessage);
			break;
		case ServerOp::MapSlice:
			onMapSlice(incomingMessage);
			break;
		case ServerOp::TileUpdate:
			onTileUpdate(incomingMessage);
			break;
		case ServerOp::CreatureAdd:
			onCreatureAdd(incomingMessage);
			break;
		case ServerOp::CreatureRemove:
			onCreatureRemove(incomingMessage);
			break;
		case ServerOp::CreatureMove:
			onCreatureMove(incomingMessage);
			break;
		case ServerOp::CreatureTurn:
			onCreatureTurn(incomingMessage);
			break;
		case ServerOp::CreatureSay:
			onCreatureSay(incomingMessage);
			break;
		case ServerOp::CancelWalk:
			onCancelWalk(incomingMessage);
			break;
		case ServerOp::CreatureHealth:
			onCreatureHealth(incomingMessage);
			break;
		case ServerOp::AttackTarget:
			attackTarget = incomingMessage.get<uint32_t>();
			incomingMessage.expectEnd();
			break;
		case ServerOp::MagicEffect:
			onMagicEffect(incomingMessage);
			break;
		case ServerOp::TextMessage:
			onTextMessage(incomingMessage);
			break;
		case ServerOp::AnimatedText:
			onAnimatedText(incomingMessage);
			break;
		case ServerOp::PlayerStats:
			onPlayerStats(incomingMessage);
			break;
		case ServerOp::DistanceEffect:
			onDistanceEffect(incomingMessage);
			break;
		case ServerOp::InventoryContent:
			onInventoryContent(incomingMessage);
			break;
		case ServerOp::InventorySlot:
			onInventorySlot(incomingMessage);
			break;
		case ServerOp::EquipmentContent:
			onEquipmentContent(incomingMessage);
			break;
		case ServerOp::EquipmentSlot:
			onEquipmentSlot(incomingMessage);
			break;
		default:
			return false;
	}
	return true;
}

// ------------------------------------------------------------------ map

void ClientWorld::onFullMap(NetworkMessage& incomingMessage)
{
	center = incomingMessage.getPosition();
	clearWorld();
	readArea(incomingMessage, int(center.x) - VIEW_LEFT, int(center.y) - VIEW_TOP, VIEW_WIDTH, VIEW_HEIGHT);
	incomingMessage.expectEnd();
	// after a floor step the own walk animation keeps running (the position already matches)
	if (auto found = m_creatures.find(selfId); found != m_creatures.end() && found->second.position != center) {
		found->second.position = found->second.from = center;
		found->second.walkMilliseconds = 0;
	}
	hasMap = true;
	walkPending = false;
}

void ClientWorld::onMapSlice(NetworkMessage& incomingMessage)
{
	if (incomingMessage.getPosition() != center) {
		throw ProtocolError("map slice for unexpected position");
	}
	const int originX = int(int32_t(incomingMessage.get<uint32_t>()));
	const int originY = int(int32_t(incomingMessage.get<uint32_t>()));
	const int areaWidth = incomingMessage.getByte(), areaHeight = incomingMessage.getByte();
	if (areaWidth > VIEW_WIDTH || areaHeight > VIEW_HEIGHT) {
		throw ProtocolError("slice too large");
	}
	readArea(incomingMessage, originX, originY, areaWidth, areaHeight);
	incomingMessage.expectEnd();
	++slicesReceived;
}

void ClientWorld::onTileUpdate(NetworkMessage& incomingMessage)
{
	const Position position = incomingMessage.getPosition();
	NetTile tile = readTileContent(incomingMessage);
	incomingMessage.expectEnd();
	if (canSee(center, position)) {
		setTile(position, std::move(tile));
	}
}

// ------------------------------------------------------------------ creatures

void ClientWorld::onCreatureAdd(NetworkMessage& message)
{
	const Position position = message.getPosition();
	const NetCreature creature = readCreature(message);
	message.expectEnd();
	const CreatureInfo& info = learnCreature(creature);
	ClientCreature& added = m_creatures[info.id];
	added.info = info;
	added.position = added.from = position;
	added.walkMilliseconds = 0;
}

void ClientWorld::onCreatureRemove(NetworkMessage& message)
{
	const uint32_t id = message.get<uint32_t>();
	message.expectEnd();
	if (id != selfId) {
		m_creatures.erase(id); // out of view; it stays known (the attack target is cleared by the server)
	}
}

void ClientWorld::onCreatureMove(NetworkMessage& incomingMessage)
{
	const uint32_t id = incomingMessage.get<uint32_t>();
	const Position from = incomingMessage.getPosition(), to = incomingMessage.getPosition();
	const Direction direction = readDirection(incomingMessage);
	const uint16_t stepMilliseconds = incomingMessage.get<uint16_t>();
	incomingMessage.expectEnd();
	auto found = m_creatures.find(id);
	if (found == m_creatures.end()) {
		return; // unknown creature: ignore (the server sends an add when it comes into view)
	}
	ClientCreature& creature = found->second;
	creature.from = creature.position == from ? from : creature.position;
	creature.position = to;
	creature.info.direction = direction;
	creature.walkStart = ClientClock::now();
	creature.walkMilliseconds = stepMilliseconds;
	if (id == selfId) {
		center = to;
		walkPending = false;
		purgeOutOfView();
	}
}

void ClientWorld::onCreatureTurn(NetworkMessage& incomingMessage)
{
	const uint32_t id = incomingMessage.get<uint32_t>();
	const Direction direction = readDirection(incomingMessage);
	incomingMessage.expectEnd();
	if (auto found = m_creatures.find(id); found != m_creatures.end()) {
		found->second.info.direction = direction;
	}
}

void ClientWorld::onCreatureSay(NetworkMessage& incomingMessage)
{
	const uint32_t id = incomingMessage.get<uint32_t>();
	std::string name = incomingMessage.getString(64);
	incomingMessage.getPosition();
	std::string text = incomingMessage.getString(255);
	incomingMessage.expectEnd();
	if (auto found = m_creatures.find(id); found != m_creatures.end()) {
		found->second.speech = text;
		found->second.speechUntil = ClientClock::now() + SPEECH_DURATION;
	}
	addChat(name + ": " + text, MessageType::Speech);
}

void ClientWorld::onCancelWalk(NetworkMessage& incomingMessage)
{
	const Direction direction = readDirection(incomingMessage);
	incomingMessage.expectEnd();
	walkPending = false;
	if (auto found = m_creatures.find(selfId); found != m_creatures.end()) {
		found->second.info.direction = direction;
	}
}

void ClientWorld::onCreatureHealth(NetworkMessage& incomingMessage)
{
	const uint32_t id = incomingMessage.get<uint32_t>();
	const uint8_t health = incomingMessage.getByte();
	incomingMessage.expectEnd();
	if (health > 100) {
		throw ProtocolError("bad health");
	}
	if (auto found = m_creatures.find(id); found != m_creatures.end()) {
		found->second.info.health = health;
	}
}

// ------------------------------------------------------------------ effects, texts, stats

std::chrono::milliseconds ClientMissile::flightTime() const
{
	const int deltaX = int(to.x) - int(from.x);
	const int deltaY = int(to.y) - int(from.y);
	const double tiles = std::max(1.0, std::sqrt(double(deltaX * deltaX + deltaY * deltaY)));
	return std::chrono::milliseconds(int64_t(tiles * double(millisecondsPerTile)));
}

void ClientWorld::pruneEffects(ClientClock::time_point now)
{
	std::erase_if(effects, [&](const ClientEffect& effect) { return now - effect.start >= effect.duration; });
	std::erase_if(missiles, [&](const ClientMissile& missile) { return now - missile.start >= missile.flightTime(); });
}

void ClientWorld::onMagicEffect(NetworkMessage& incomingMessage)
{
	const Position position = incomingMessage.getPosition();
	const EffectId id = incomingMessage.getByte();
	incomingMessage.expectEnd();
	const AnimationType* effect = m_assets.effect(id);
	if (!effect) {
		throw ProtocolError("unknown effect");
	}
	effects.push_back({position, id, ClientClock::now(),
	                   std::chrono::milliseconds(effect->sprite.frameCount() * effect->sprite.frameMilliseconds)});
}

void ClientWorld::onTextMessage(NetworkMessage& incomingMessage)
{
	const uint8_t type = incomingMessage.getByte();
	std::string text = incomingMessage.getString(1024);
	incomingMessage.expectEnd();
	if (!isValidServerMessageType(type)) {
		throw ProtocolError("bad message type");
	}
	addChat(std::move(text), static_cast<MessageType>(type));
}

void ClientWorld::onAnimatedText(NetworkMessage& incomingMessage)
{
	const Position position = incomingMessage.getPosition();
	const uint8_t color = incomingMessage.getByte();
	std::string text = incomingMessage.getString(16);
	incomingMessage.expectEnd();
	if (color > uint8_t(TextColor::PlayerDamage)) {
		throw ProtocolError("bad text color");
	}
	texts.push_back({position, static_cast<TextColor>(color), std::move(text), ClientClock::now()});
	if (texts.size() > MAX_ANIMATED_TEXTS) {
		texts.erase(texts.begin());
	}
}

void ClientWorld::onPlayerStats(NetworkMessage& incomingMessage)
{
	stats.health = incomingMessage.get<uint32_t>();
	stats.maxHealth = incomingMessage.get<uint32_t>();
	stats.mana = incomingMessage.get<uint32_t>();
	stats.maxMana = incomingMessage.get<uint32_t>();
	stats.level = incomingMessage.get<uint16_t>();
	stats.experience = incomingMessage.get<uint64_t>();
	stats.levelStart = incomingMessage.get<uint64_t>();
	stats.nextLevel = incomingMessage.get<uint64_t>();
	stats.attack = uint16_t(incomingMessage.get<uint16_t>());
	stats.defense = uint16_t(incomingMessage.get<uint16_t>());
	stats.armor = uint16_t(incomingMessage.get<uint16_t>());
	stats.speed = int16_t(incomingMessage.get<uint16_t>());
	incomingMessage.expectEnd();
}

// ------------------------------------------------------------------ missiles, inventory

void ClientWorld::onDistanceEffect(NetworkMessage& incomingMessage)
{
	const Position from = incomingMessage.getPosition();
	const Position to = incomingMessage.getPosition();
	const MissileId type = incomingMessage.getByte();
	incomingMessage.expectEnd();
	const AnimationType* missile = m_assets.missile(type);
	if (!missile) {
		throw ProtocolError("unknown missile");
	}
	const uint8_t phase = missile->sprite.isSynchronised ? 0 : randomAnimationPhase();
	missiles.push_back({from, to, type, ClientClock::now(), m_assets.settings.missileMillisecondsPerTile, phase});
	if (missiles.size() > MAX_MISSILES) {
		missiles.erase(missiles.begin());
	}
}

// u16 item id (0 = empty slot), u16 count
std::optional<Item> ClientWorld::readInventoryItem(NetworkMessage& incomingMessage) const
{
	const uint16_t id = incomingMessage.get<uint16_t>();
	const uint16_t count = incomingMessage.get<uint16_t>();
	if (id == 0) {
		return std::nullopt;
	}
	if (!m_types.get(id) || count == 0) {
		throw ProtocolError("bad inventory item");
	}
	return Item(id, count);
}

void ClientWorld::onInventoryContent(NetworkMessage& incomingMessage)
{
	const uint8_t slotCount = incomingMessage.getByte();
	Inventory received(slotCount);
	for (size_t slot = 0; slot < slotCount; ++slot) {
		received.setSlot(slot, readInventoryItem(incomingMessage));
	}
	incomingMessage.expectEnd();
	inventory = std::move(received);
	++inventoryVersion;
}

void ClientWorld::onInventorySlot(NetworkMessage& incomingMessage)
{
	const uint8_t slot = incomingMessage.getByte();
	std::optional<Item> item = readInventoryItem(incomingMessage);
	incomingMessage.expectEnd();
	if (!inventory.isValidSlot(slot)) {
		throw ProtocolError("bad inventory slot");
	}
	inventory.setSlot(slot, std::move(item));
	++inventoryVersion;
}

void ClientWorld::onEquipmentContent(NetworkMessage& incomingMessage)
{
	const uint8_t slotCount = incomingMessage.getByte();
	if (slotCount != EQUIP_SLOT_COUNT) {
		throw ProtocolError("bad equipment slot count");
	}
	Equipment received;
	for (size_t slot = 0; slot < slotCount; ++slot) {
		received.setSlot(static_cast<EquipSlot>(slot), readInventoryItem(incomingMessage));
	}
	incomingMessage.expectEnd();
	equipment = std::move(received);
	++inventoryVersion;
}

void ClientWorld::onEquipmentSlot(NetworkMessage& incomingMessage)
{
	const uint8_t slot = incomingMessage.getByte();
	std::optional<Item> item = readInventoryItem(incomingMessage);
	incomingMessage.expectEnd();
	if (!isValidEquipSlot(slot)) {
		throw ProtocolError("bad equipment slot");
	}
	equipment.setSlot(static_cast<EquipSlot>(slot), std::move(item));
	++inventoryVersion;
}

} // namespace g2d
