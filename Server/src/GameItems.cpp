// World items, the inventory, the equipment and moving items between them (part of Game).
#include "Game.h"
#include "ScriptEngine.h"

#include <algorithm>

namespace g2d {

namespace {

constexpr int THROW_RANGE = 7; // tiles an item can be dropped or thrown away from the player

int chebyshevDistance(const Position& a, const Position& b)
{
	return std::max(std::abs(int(a.x) - int(b.x)), std::abs(int(a.y) - int(b.y)));
}

// Amount a drag moves: 0 or more than the stack means the whole stack.
uint16_t requestedCount(uint16_t count, uint16_t stackSize)
{
	return count == 0 || count > stackSize ? stackSize : count;
}

} // namespace

// ------------------------------------------------------------------ world items

bool Game::addItem(const Position& pos, const Item& item)
{
	if (!Map::isValidPosition(pos) || !m_items.get(item.typeId) || item.count == 0) {
		return false;
	}
	if (!g_map.getOrCreateTile(pos).addItemStacked(item, m_items, MAX_ITEMS_PER_TILE)) {
		return false;
	}
	sendTileUpdate(pos);
	return true;
}

bool Game::removeItem(const Position& pos, uint16_t typeId, uint16_t count)
{
	Tile* tile = g_map.getTile(pos);
	if (!tile || tile->removeItemsOfType(typeId, count) == 0) {
		return false;
	}
	sendTileUpdate(pos);
	return true;
}

// ------------------------------------------------------------------ inventory / equipment messages

void Game::sendInventory(Player& p)
{
	auto w = message(ServerOp::InventoryContent);
	w.addByte(static_cast<uint8_t>(p.inventory.slotCount()));
	for (size_t slot = 0; slot < p.inventory.slotCount(); ++slot) {
		const auto& item = p.inventory.slot(slot);
		w.add<uint16_t>(item ? item->typeId : uint16_t(0));
		w.add<uint16_t>(item ? item->count : uint16_t(0));
	}
	p.send(std::move(w));
}

void Game::sendInventorySlot(Player& p, size_t slot)
{
	const auto& item = p.inventory.slot(slot);
	auto w = message(ServerOp::InventorySlot);
	w.addByte(static_cast<uint8_t>(slot));
	w.add<uint16_t>(item ? item->typeId : uint16_t(0));
	w.add<uint16_t>(item ? item->count : uint16_t(0));
	p.send(std::move(w));
}

void Game::sendEquipment(Player& p)
{
	auto w = message(ServerOp::EquipmentContent);
	w.addByte(static_cast<uint8_t>(EQUIP_SLOT_COUNT));
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		const auto& item = p.equipment.slot(static_cast<EquipSlot>(slot));
		w.add<uint16_t>(item ? item->typeId : uint16_t(0));
		w.add<uint16_t>(item ? item->count : uint16_t(0));
	}
	p.send(std::move(w));
}

void Game::sendEquipmentSlot(Player& p, EquipSlot slot)
{
	const auto& item = p.equipment.slot(slot);
	auto w = message(ServerOp::EquipmentSlot);
	w.addByte(static_cast<uint8_t>(slot));
	w.add<uint16_t>(item ? item->typeId : uint16_t(0));
	w.add<uint16_t>(item ? item->count : uint16_t(0));
	p.send(std::move(w));
}

// ------------------------------------------------------------------ stats

// Sums the attributes of the worn items; max health and walking speed follow.
void Game::recalculateStats(Player& p)
{
	EquipmentBonus bonus;
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		const auto& item = p.equipment.slot(static_cast<EquipSlot>(slot));
		const ItemType* type = item ? m_items.get(item->typeId) : nullptr;
		if (!type || type->attributes.slot != static_cast<EquipSlot>(slot)) {
			continue; // only items worn in their own slot count
		}
		const ItemAttributes& a = type->attributes;
		bonus.attack += a.attack;
		bonus.defense += a.defense;
		bonus.armor += a.armor;
		bonus.maxHealth += a.maxHealth;
		bonus.speed += a.speed;
	}
	p.bonus = bonus;
	p.maxHealth = std::max(1, maxHealthForLevel(p.level) + bonus.maxHealth);
	p.health = std::min(p.health, p.maxHealth);
	const int speedPercent = std::max(10, 100 + bonus.speed);
	p.info.stepMs = uint16_t(std::clamp(m_config.playerStepMs * 100 / speedPercent, 50, 5000));
}

void Game::equipmentChanged(Player& p, EquipSlot slot)
{
	const uint8_t pct = p.info.health;
	recalculateStats(p);
	p.info.health = p.healthPercent();
	sendEquipmentSlot(p, slot);
	sendPlayerStats(p);
	if (p.info.health != pct) {
		sendCreatureHealth(p);
	}
}

// ------------------------------------------------------------------ items for scripts

uint16_t Game::putIntoInventory(Player& p, const Item& item, std::optional<uint8_t> preferred)
{
	uint16_t remaining = preferred && p.inventory.isValidSlot(*preferred)
	                         ? p.inventory.addToSlot(*preferred, item, m_items)
	                         : item.count;
	if (remaining > 0) {
		Item rest = item;
		rest.count = remaining;
		remaining = p.inventory.add(rest, m_items);
	}
	return remaining;
}

uint16_t Game::giveItem(Player& p, const Item& item)
{
	const uint16_t remaining = putIntoInventory(p, item, std::nullopt);
	if (remaining > 0) {
		Item rest = item;
		rest.count = remaining;
		addItem(p.pos, rest);
	}
	sendInventory(p);
	return uint16_t(item.count - remaining);
}

uint32_t Game::itemCount(const Player& p, uint16_t typeId) const
{
	uint32_t total = 0;
	for (size_t slot = 0; slot < p.inventory.slotCount(); ++slot) {
		if (const auto& item = p.inventory.slot(slot); item && item->typeId == typeId) {
			total += item->count;
		}
	}
	return total;
}

bool Game::takeItem(Player& p, uint16_t typeId, uint16_t count)
{
	if (itemCount(p, typeId) < count) {
		return false;
	}
	for (size_t slot = p.inventory.slotCount(); slot-- > 0 && count > 0;) {
		const auto& item = p.inventory.slot(slot);
		if (!item || item->typeId != typeId) {
			continue;
		}
		const uint16_t taken = std::min(count, item->count);
		p.inventory.take(slot, taken);
		count = uint16_t(count - taken);
		sendInventorySlot(p, slot);
	}
	return true;
}

bool Game::removeInventoryItem(Player& p, uint8_t slot, uint16_t count)
{
	if (!p.inventory.isValidSlot(slot) || !p.inventory.slot(slot) || p.inventory.slot(slot)->count < count) {
		return false;
	}
	p.inventory.take(slot, count);
	sendInventorySlot(p, slot);
	return true;
}

// ------------------------------------------------------------------ moving items

std::optional<Item> Game::peekItem(Player& p, const ItemLocation& from)
{
	switch (from.type) {
		case ItemLocationType::Inventory:
			return p.inventory.isValidSlot(from.slot) ? p.inventory.slot(from.slot) : std::nullopt;
		case ItemLocationType::Equipment:
			return isValidEquipSlot(from.slot) ? p.equipment.slot(static_cast<EquipSlot>(from.slot)) : std::nullopt;
		case ItemLocationType::World:
			if (const Tile* tile = g_map.getTile(from.position)) {
				for (size_t index = tile->items().size(); index-- > 0;) {
					const ItemType* type = m_items.get(tile->items()[index].typeId);
					if (type && type->movable) {
						return tile->items()[index];
					}
				}
			}
			return std::nullopt;
	}
	return std::nullopt;
}

void Game::playerMoveItem(uint32_t playerId, const ItemLocation& from, const ItemLocation& to, uint16_t count)
{
	Player* p = getPlayer(playerId);
	if (!p) {
		return;
	}
	const std::optional<Item> moving = peekItem(*p, from);
	if (!moving || !m_scripts->callbackMoveItem(*p, *moving, requestedCount(count, moving->count), from, to)) {
		return;
	}
	if (!(p = getPlayer(playerId))) {
		return;
	}
	if (to.type == ItemLocationType::Equipment) {
		if (from.type != ItemLocationType::Equipment || from.slot != to.slot) {
			equipItem(*p, from, static_cast<EquipSlot>(to.slot));
		}
		return;
	}
	if (from.type == ItemLocationType::Equipment) {
		unequipItem(*p, static_cast<EquipSlot>(from.slot), to);
		return;
	}
	const bool fromInventory = from.type == ItemLocationType::Inventory;
	const bool toInventory = to.type == ItemLocationType::Inventory;
	if (fromInventory && toInventory) {
		moveInventoryItem(*p, from.slot, to.slot, count);
	} else if (toInventory) {
		pickUpItem(*p, from, to.slot, count);
	} else if (fromInventory) {
		dropItem(*p, from.slot, to.position, count);
	} else {
		moveWorldItem(*p, from, to.position, count);
	}
}

void Game::moveInventoryItem(Player& p, uint8_t from, uint8_t to, uint16_t count)
{
	if (!p.inventory.isValidSlot(from) || !p.inventory.isValidSlot(to)) {
		return;
	}
	if (p.inventory.move(from, to, count, m_items) == InventoryMove::Failed) {
		sendTextMessage(p, "You cannot put that there.", MessageType::Warning);
		return;
	}
	sendInventorySlot(p, from);
	sendInventorySlot(p, to);
}

std::optional<size_t> Game::takeableItemIndex(Player& p, const ItemLocation& from)
{
	if (from.position.z != p.pos.z || !from.position.isAdjacent(p.pos)) {
		sendTextMessage(p, "You are too far away.", MessageType::Warning);
		return std::nullopt;
	}
	const Tile* tile = g_map.getTile(from.position);
	if (!tile) {
		return std::nullopt;
	}
	for (size_t index = tile->items().size(); index-- > 0;) {
		const ItemType* type = m_items.get(tile->items()[index].typeId);
		if (!type || !type->movable) {
			continue;
		}
		if (from.itemId && tile->items()[index].typeId != from.itemId) {
			return std::nullopt; // the client saw another item: its view is outdated, the next tile update fixes it
		}
		return index;
	}
	sendTextMessage(p, "You cannot move this.", MessageType::Warning);
	return std::nullopt;
}

// Same floor, within THROW_RANGE, visible and a tile items can lie on.
bool Game::canThrowTo(Player& p, const Position& to)
{
	if (to.z != p.pos.z || chebyshevDistance(to, p.pos) > THROW_RANGE || !hasLineOfSight(p.pos, to)) {
		sendTextMessage(p, "You cannot throw there.", MessageType::Warning);
		return false;
	}
	const Tile* tile = g_map.getTile(to);
	if (!tile || !tile->hasGround(m_items) || tile->hasBlockingItem(m_items)) {
		sendTextMessage(p, "There is no room.", MessageType::Warning);
		return false;
	}
	return true;
}

// World -> inventory: into the slot when it fits there, the rest into any stack or free slot.
void Game::pickUpItem(Player& p, const ItemLocation& from, uint8_t toSlot, uint16_t count)
{
	const auto index = takeableItemIndex(p, from);
	if (!index) {
		return;
	}
	Tile* tile = g_map.getTile(from.position);
	Item moving = tile->items()[*index];
	moving.count = requestedCount(count, moving.count);
	const uint16_t remaining = putIntoInventory(p, moving, toSlot);
	const uint16_t placed = uint16_t(moving.count - remaining);
	if (placed == 0) {
		sendTextMessage(p, "You have no room for this.", MessageType::Warning);
		return;
	}
	tile->removeItemCount(*index, placed);
	sendTileUpdate(from.position);
	sendInventory(p);
}

// Inventory -> world.
void Game::dropItem(Player& p, uint8_t fromSlot, const Position& to, uint16_t count)
{
	if (!p.inventory.isValidSlot(fromSlot) || !p.inventory.slot(fromSlot) || !canThrowTo(p, to)) {
		return;
	}
	const uint16_t stackSize = p.inventory.slot(fromSlot)->count;
	std::optional<Item> moving = p.inventory.take(fromSlot, requestedCount(count, stackSize));
	if (!g_map.getOrCreateTile(to).addItemStacked(*moving, m_items, MAX_ITEMS_PER_TILE)) {
		p.inventory.addToSlot(fromSlot, *moving, m_items); // the slot still holds the rest or is empty: always fits
		sendTextMessage(p, "There is no room.", MessageType::Warning);
		return;
	}
	sendTileUpdate(to);
	sendInventorySlot(p, fromSlot);
}

// World -> world (pushing / throwing items around).
void Game::moveWorldItem(Player& p, const ItemLocation& from, const Position& to, uint16_t count)
{
	if (from.position == to) {
		return;
	}
	const auto index = takeableItemIndex(p, from);
	if (!index || !canThrowTo(p, to)) {
		return;
	}
	Tile* source = g_map.getTile(from.position);
	Item moving = source->items()[*index];
	moving.count = requestedCount(count, moving.count);
	if (!g_map.getOrCreateTile(to).addItemStacked(moving, m_items, MAX_ITEMS_PER_TILE)) {
		sendTextMessage(p, "There is no room.", MessageType::Warning);
		return;
	}
	source->removeItemCount(*index, moving.count);
	sendTileUpdate(from.position);
	sendTileUpdate(to);
}

// ------------------------------------------------------------------ equipment

bool Game::canEquip(Player& p, const Item& item, EquipSlot slot, bool tellPlayer)
{
	const ItemType* type = m_items.get(item.typeId);
	if (type && type->attributes.slot == slot) {
		return true;
	}
	if (tellPlayer) {
		sendTextMessage(p, "You cannot dress this object there.", MessageType::Warning);
	}
	return false;
}

// Inventory or world -> equipment slot (the whole stack). An item already worn there goes to the source
// inventory slot (a swap) or, for items picked up from the world, anywhere in the inventory.
void Game::equipItem(Player& p, const ItemLocation& from, EquipSlot slot)
{
	const uint32_t id = p.id();
	std::optional<Item> item;
	std::optional<size_t> worldIndex;
	if (from.type == ItemLocationType::Inventory) {
		if (p.inventory.isValidSlot(from.slot)) {
			item = p.inventory.slot(from.slot);
		}
	} else if (from.type == ItemLocationType::World) {
		worldIndex = takeableItemIndex(p, from);
		if (worldIndex) {
			item = g_map.getTile(from.position)->items()[*worldIndex];
		}
	}
	if (!item || !canEquip(p, *item, slot, true)) {
		return;
	}
	const std::optional<Item> worn = p.equipment.slot(slot);
	if (worn && !m_scripts->callbackDeEquip(p, *worn, slot)) {
		return;
	}
	if (!getPlayer(id) || !m_scripts->callbackEquip(p, *item, slot) || !getPlayer(id)) {
		return;
	}
	if (from.type == ItemLocationType::Inventory) {
		if (!p.inventory.slot(from.slot) || !(*p.inventory.slot(from.slot) == *item)) {
			return; // a script changed the inventory meanwhile
		}
		p.inventory.setSlot(from.slot, worn); // swap (or empty the slot)
		sendInventorySlot(p, from.slot);
	} else {
		Tile* tile = g_map.getTile(from.position);
		if (!tile || *worldIndex >= tile->items().size() || !(tile->items()[*worldIndex] == *item)) {
			return;
		}
		if (worn && putIntoInventory(p, *worn, std::nullopt) > 0) {
			sendInventory(p);
			sendTextMessage(p, "You have no room for the item you are wearing there.", MessageType::Warning);
			return;
		}
		tile->removeItemCount(*worldIndex, item->count);
		sendTileUpdate(from.position);
		sendInventory(p);
	}
	p.equipment.setSlot(slot, item);
	equipmentChanged(p, slot);
}

// Equipment slot -> inventory slot (or any free one) or the world.
void Game::unequipItem(Player& p, EquipSlot slot, const ItemLocation& to)
{
	const uint32_t id = p.id();
	const std::optional<Item> worn = p.equipment.slot(slot);
	if (!worn || to.type == ItemLocationType::Equipment) {
		return;
	}
	if (to.type == ItemLocationType::World && !canThrowTo(p, to.position)) {
		return;
	}
	if (!m_scripts->callbackDeEquip(p, *worn, slot) || !getPlayer(id) || !(p.equipment.slot(slot) == worn)) {
		return;
	}
	if (to.type == ItemLocationType::World) {
		if (!g_map.getOrCreateTile(to.position).addItemStacked(*worn, m_items, MAX_ITEMS_PER_TILE)) {
			sendTextMessage(p, "There is no room.", MessageType::Warning);
			return;
		}
		sendTileUpdate(to.position);
	} else {
		// the whole stack must fit, otherwise nothing moves
		Inventory trial = p.inventory;
		const auto preferred = p.inventory.isValidSlot(to.slot) ? std::optional<uint8_t>(to.slot) : std::nullopt;
		if (putIntoInventory(p, *worn, preferred) > 0) {
			p.inventory = std::move(trial);
			sendTextMessage(p, "You have no room for this.", MessageType::Warning);
			return;
		}
		sendInventory(p);
	}
	p.equipment.setSlot(slot, std::nullopt);
	equipmentChanged(p, slot);
}

// ------------------------------------------------------------------ using items of the inventory / equipment

void Game::playerUseItem(uint32_t playerId, const ItemLocation& location)
{
	Player* p = getPlayer(playerId);
	if (!p || location.type == ItemLocationType::World) {
		return;
	}
	const std::optional<Item> item = peekItem(*p, location);
	if (!item) {
		return;
	}
	if (m_scripts->onUse(*p, *item, std::nullopt, location)) {
		return;
	}
	if (!(p = getPlayer(playerId))) {
		return;
	}
	if (location.type == ItemLocationType::Equipment) {
		unequipItem(*p, static_cast<EquipSlot>(location.slot), ItemLocation::inventory(UINT8_MAX)); // any free slot
		return;
	}
	const ItemType* type = m_items.get(item->typeId);
	if (type && type->attributes.slot) {
		equipItem(*p, location, *type->attributes.slot);
		return;
	}
	sendTextMessage(*p, lookText(*p, *item, std::nullopt), MessageType::Look);
}

} // namespace g2d
