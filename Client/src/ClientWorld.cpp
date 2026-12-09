#include "ClientWorld.h"

#include <algorithm>
#include <cmath>

namespace g2d {

namespace {

constexpr size_t MAX_CHAT_LINES = 8;
constexpr size_t MAX_ANIMATED_TEXTS = 64;
constexpr size_t MAX_MISSILES = 64;
constexpr auto SPEECH_DURATION = std::chrono::seconds(4);

Direction readDirection(NetworkMessage& r)
{
	const uint8_t d = r.getByte();
	if (!isValidDirection(d)) {
		throw ProtocolError("bad direction");
	}
	return static_cast<Direction>(d);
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

void ClientWorld::placeCreature(const CreatureInfo& info, const Position& p)
{
	auto [it, inserted] = m_creatures.try_emplace(info.id);
	ClientCreature& c = it->second;
	c.info = info;
	if (inserted || c.pos != p) { // keep a running walk animation when the position is unchanged
		c.pos = c.from = p;
		c.walkMs = 0;
	}
}

void ClientWorld::setTile(const Position& p, NetTile&& t)
{
	for (auto& info : t.creatures) {
		placeCreature(info, p);
	}
	t.creatures.clear();
	if (t.items.empty() && t.tileFlags == 0) {
		m_tiles.erase(p);
	} else {
		m_tiles[p] = std::move(t);
	}
	++tilesReceived;
}

void ClientWorld::readArea(NetworkMessage& r, int x0, int y0, int w, int h)
{
	decodeArea(r, x0, y0, center.z, w, h, [&](const Position& p, NetTile&& t) { setTile(p, std::move(t)); });
}

void ClientWorld::purgeOutOfView()
{
	std::erase_if(m_tiles, [&](auto& kv) { return !canSee(center, kv.first); });
	std::erase_if(m_creatures, [&](auto& kv) { return kv.first != selfId && !canSee(center, kv.second.pos); });
}

void ClientWorld::clearWorld()
{
	m_tiles.clear();
	std::erase_if(m_creatures, [&](auto& kv) { return kv.first != selfId; });
}

bool ClientWorld::isBlocked(const Position& p) const
{
	const NetTile* t = tile(p);
	if (!t || t->items.empty()) {
		return true;
	}
	const ItemType* ground = m_types.get(t->items.front().id);
	if (!ground || ground->kind != ItemKind::Ground) {
		return true;
	}
	const bool blockingItem = std::any_of(t->items.begin(), t->items.end(), [&](const NetItem& it) {
		const ItemType* type = m_types.get(it.id);
		return type && type->blocking;
	});
	return blockingItem || (t->tileFlags & 4) != 0;
}

int ClientWorld::firstVisibleFloor() const
{
	// Hide upper floors that cover the player (roofs, upper storeys).
	const int first = center.z > SURFACE_Z ? std::max(0, int(center.z) - 2) : 0;
	for (int z = int(center.z) - 1; z >= first; --z) {
		const int offset = int(center.z) - z;
		const NetTile* t = tile({uint16_t(center.x + offset), uint16_t(center.y + offset), uint8_t(z)});
		if (t && !t->items.empty()) {
			return z + 1;
		}
	}
	return first;
}

// ------------------------------------------------------------------ message dispatch

bool ClientWorld::handle(ServerOp op, NetworkMessage& r)
{
	switch (op) {
		case ServerOp::MapDescription:
		case ServerOp::FloorChange:
			onFullMap(r);
			break;
		case ServerOp::MapSlice:
			onMapSlice(r);
			break;
		case ServerOp::TileUpdate:
			onTileUpdate(r);
			break;
		case ServerOp::CreatureAdd:
			onCreatureAdd(r);
			break;
		case ServerOp::CreatureRemove:
			onCreatureRemove(r);
			break;
		case ServerOp::CreatureMove:
			onCreatureMove(r);
			break;
		case ServerOp::CreatureTurn:
			onCreatureTurn(r);
			break;
		case ServerOp::CreatureSay:
			onCreatureSay(r);
			break;
		case ServerOp::CancelWalk:
			onCancelWalk(r);
			break;
		case ServerOp::CreatureHealth:
			onCreatureHealth(r);
			break;
		case ServerOp::AttackTarget:
			attackTarget = r.get<uint32_t>();
			r.expectEnd();
			break;
		case ServerOp::MagicEffect:
			onMagicEffect(r);
			break;
		case ServerOp::TextMessage:
			onTextMessage(r);
			break;
		case ServerOp::AnimatedText:
			onAnimatedText(r);
			break;
		case ServerOp::PlayerStats:
			onPlayerStats(r);
			break;
		case ServerOp::DistanceEffect:
			onDistanceEffect(r);
			break;
		case ServerOp::InventoryContent:
			onInventoryContent(r);
			break;
		case ServerOp::InventorySlot:
			onInventorySlot(r);
			break;
		case ServerOp::EquipmentContent:
			onEquipmentContent(r);
			break;
		case ServerOp::EquipmentSlot:
			onEquipmentSlot(r);
			break;
		default:
			return false;
	}
	return true;
}

// ------------------------------------------------------------------ map

void ClientWorld::onFullMap(NetworkMessage& r)
{
	center = r.getPosition();
	clearWorld();
	readArea(r, int(center.x) - VIEW_LEFT, int(center.y) - VIEW_TOP, VIEW_W, VIEW_H);
	r.expectEnd();
	// after a floor step the own walk animation keeps running (the position already matches)
	if (auto it = m_creatures.find(selfId); it != m_creatures.end() && it->second.pos != center) {
		it->second.pos = it->second.from = center;
		it->second.walkMs = 0;
	}
	hasMap = true;
	walkPending = false;
}

void ClientWorld::onMapSlice(NetworkMessage& r)
{
	if (r.getPosition() != center) {
		throw ProtocolError("map slice for unexpected position");
	}
	const int x0 = int(int32_t(r.get<uint32_t>()));
	const int y0 = int(int32_t(r.get<uint32_t>()));
	const int w = r.getByte(), h = r.getByte();
	if (w > VIEW_W || h > VIEW_H) {
		throw ProtocolError("slice too large");
	}
	readArea(r, x0, y0, w, h);
	r.expectEnd();
	++slicesReceived;
}

void ClientWorld::onTileUpdate(NetworkMessage& r)
{
	const Position p = r.getPosition();
	NetTile t = readTileContent(r);
	r.expectEnd();
	if (canSee(center, p)) {
		setTile(p, std::move(t));
	}
}

// ------------------------------------------------------------------ creatures

void ClientWorld::onCreatureAdd(NetworkMessage& r)
{
	const Position p = r.getPosition();
	const CreatureInfo info = readCreature(r);
	r.expectEnd();
	ClientCreature& c = m_creatures[info.id];
	c.info = info;
	c.pos = c.from = p;
	c.walkMs = 0;
}

void ClientWorld::onCreatureRemove(NetworkMessage& r)
{
	const uint32_t id = r.get<uint32_t>();
	r.expectEnd();
	if (id != selfId) {
		m_creatures.erase(id);
	}
	if (id == attackTarget) {
		attackTarget = 0;
	}
}

void ClientWorld::onCreatureMove(NetworkMessage& r)
{
	const uint32_t id = r.get<uint32_t>();
	const Position from = r.getPosition(), to = r.getPosition();
	const Direction dir = readDirection(r);
	const uint16_t ms = r.get<uint16_t>();
	r.expectEnd();
	auto it = m_creatures.find(id);
	if (it == m_creatures.end()) {
		return; // unknown creature: ignore (the server sends an add when it comes into view)
	}
	ClientCreature& c = it->second;
	c.from = c.pos == from ? from : c.pos;
	c.pos = to;
	c.info.dir = dir;
	c.walkStart = ClientClock::now();
	c.walkMs = ms;
	if (id == selfId) {
		center = to;
		walkPending = false;
		purgeOutOfView();
	}
}

void ClientWorld::onCreatureTurn(NetworkMessage& r)
{
	const uint32_t id = r.get<uint32_t>();
	const Direction dir = readDirection(r);
	r.expectEnd();
	if (auto it = m_creatures.find(id); it != m_creatures.end()) {
		it->second.info.dir = dir;
	}
}

void ClientWorld::onCreatureSay(NetworkMessage& r)
{
	const uint32_t id = r.get<uint32_t>();
	std::string name = r.getString(64);
	r.getPosition();
	std::string text = r.getString(255);
	r.expectEnd();
	if (auto it = m_creatures.find(id); it != m_creatures.end()) {
		it->second.speech = text;
		it->second.speechUntil = ClientClock::now() + SPEECH_DURATION;
	}
	addChat(name + ": " + text, MessageType::Speech);
}

void ClientWorld::onCancelWalk(NetworkMessage& r)
{
	const Direction dir = readDirection(r);
	r.expectEnd();
	walkPending = false;
	if (auto it = m_creatures.find(selfId); it != m_creatures.end()) {
		it->second.info.dir = dir;
	}
}

void ClientWorld::onCreatureHealth(NetworkMessage& r)
{
	const uint32_t id = r.get<uint32_t>();
	const uint8_t health = r.getByte();
	r.expectEnd();
	if (health > 100) {
		throw ProtocolError("bad health");
	}
	if (auto it = m_creatures.find(id); it != m_creatures.end()) {
		it->second.info.health = health;
	}
}

// ------------------------------------------------------------------ effects, texts, stats

std::chrono::milliseconds ClientMissile::flightTime() const
{
	const int dx = int(to.x) - int(from.x);
	const int dy = int(to.y) - int(from.y);
	const double tiles = std::max(1.0, std::sqrt(double(dx * dx + dy * dy)));
	return std::chrono::milliseconds(int64_t(tiles * double(msPerTile)));
}

void ClientWorld::pruneEffects(ClientClock::time_point now)
{
	std::erase_if(effects, [&](const ClientEffect& effect) { return now - effect.start >= effect.duration; });
	std::erase_if(missiles, [&](const ClientMissile& missile) { return now - missile.start >= missile.flightTime(); });
}

void ClientWorld::onMagicEffect(NetworkMessage& r)
{
	const Position p = r.getPosition();
	const EffectId id = r.getByte();
	r.expectEnd();
	const AnimationType* effect = m_assets.effect(id);
	if (!effect) {
		throw ProtocolError("unknown effect");
	}
	effects.push_back({p, id, ClientClock::now(), std::chrono::milliseconds(effect->frames * effect->frameMs)});
}

void ClientWorld::onTextMessage(NetworkMessage& r)
{
	const uint8_t type = r.getByte();
	std::string text = r.getString(1024);
	r.expectEnd();
	if (!isValidServerMessageType(type)) {
		throw ProtocolError("bad message type");
	}
	addChat(std::move(text), static_cast<MessageType>(type));
}

void ClientWorld::onAnimatedText(NetworkMessage& r)
{
	const Position p = r.getPosition();
	const uint8_t color = r.getByte();
	std::string text = r.getString(16);
	r.expectEnd();
	if (color > uint8_t(TextColor::PlayerDamage)) {
		throw ProtocolError("bad text color");
	}
	texts.push_back({p, static_cast<TextColor>(color), std::move(text), ClientClock::now()});
	if (texts.size() > MAX_ANIMATED_TEXTS) {
		texts.erase(texts.begin());
	}
}

void ClientWorld::onPlayerStats(NetworkMessage& r)
{
	stats.health = r.get<uint32_t>();
	stats.maxHealth = r.get<uint32_t>();
	stats.level = r.get<uint16_t>();
	stats.experience = r.get<uint64_t>();
	stats.levelStart = r.get<uint64_t>();
	stats.nextLevel = r.get<uint64_t>();
	stats.attack = int16_t(r.get<uint16_t>());
	stats.defense = int16_t(r.get<uint16_t>());
	stats.armor = int16_t(r.get<uint16_t>());
	stats.speed = int16_t(r.get<uint16_t>());
	r.expectEnd();
}

// ------------------------------------------------------------------ missiles, inventory

void ClientWorld::onDistanceEffect(NetworkMessage& r)
{
	const Position from = r.getPosition();
	const Position to = r.getPosition();
	const MissileId type = r.getByte();
	r.expectEnd();
	if (!m_assets.missile(type)) {
		throw ProtocolError("unknown missile");
	}
	missiles.push_back({from, to, type, ClientClock::now(), m_assets.missileMsPerTile});
	if (missiles.size() > MAX_MISSILES) {
		missiles.erase(missiles.begin());
	}
}

// u16 item id (0 = empty slot), u16 count
std::optional<Item> ClientWorld::readInventoryItem(NetworkMessage& r) const
{
	const uint16_t id = r.get<uint16_t>();
	const uint16_t count = r.get<uint16_t>();
	if (id == 0) {
		return std::nullopt;
	}
	if (!m_types.get(id) || count == 0) {
		throw ProtocolError("bad inventory item");
	}
	return Item(id, count);
}

void ClientWorld::onInventoryContent(NetworkMessage& r)
{
	const uint8_t slotCount = r.getByte();
	Inventory received(slotCount);
	for (size_t slot = 0; slot < slotCount; ++slot) {
		received.setSlot(slot, readInventoryItem(r));
	}
	r.expectEnd();
	inventory = std::move(received);
	++inventoryVersion;
}

void ClientWorld::onInventorySlot(NetworkMessage& r)
{
	const uint8_t slot = r.getByte();
	std::optional<Item> item = readInventoryItem(r);
	r.expectEnd();
	if (!inventory.isValidSlot(slot)) {
		throw ProtocolError("bad inventory slot");
	}
	inventory.setSlot(slot, std::move(item));
	++inventoryVersion;
}

void ClientWorld::onEquipmentContent(NetworkMessage& r)
{
	const uint8_t slotCount = r.getByte();
	if (slotCount != EQUIP_SLOT_COUNT) {
		throw ProtocolError("bad equipment slot count");
	}
	Equipment received;
	for (size_t slot = 0; slot < slotCount; ++slot) {
		received.setSlot(static_cast<EquipSlot>(slot), readInventoryItem(r));
	}
	r.expectEnd();
	equipment = std::move(received);
	++inventoryVersion;
}

void ClientWorld::onEquipmentSlot(NetworkMessage& r)
{
	const uint8_t slot = r.getByte();
	std::optional<Item> item = readInventoryItem(r);
	r.expectEnd();
	if (!isValidEquipSlot(slot)) {
		throw ProtocolError("bad equipment slot");
	}
	equipment.setSlot(static_cast<EquipSlot>(slot), std::move(item));
	++inventoryVersion;
}

} // namespace g2d
