// World items, the inventory, the equipment and moving items between them (part of Game).
#include "Core/Log.h"
#include "Game.h"
#include "ScriptEngine.h"

#include <algorithm>

namespace g2d {

namespace {

constexpr int THROW_RANGE = 7; // tiles an item can be dropped or thrown away from the player

int chebyshevDistance(const Position& from, const Position& to)
{
	return std::max(std::abs(int(from.x) - int(to.x)), std::abs(int(from.y) - int(to.y)));
}

// Amount a drag moves: 0 or more than the stack means the whole stack.
uint16_t requestedCount(uint16_t count, uint16_t stackSize)
{
	return count == 0 || count > stackSize ? stackSize : count;
}

} // namespace

// ------------------------------------------------------------------ world items

bool Game::addItem(const Position& position, const Item& item)
{
	if (!Map::isValidPosition(position) || !m_items.get(item.typeId) || item.count == 0) {
		return false;
	}
	if (!placeItemOnTile(position, item)) {
		return false;
	}
	sendTileUpdate(position);
	return true;
}

// ------------------------------------------------------------------ item decay

bool Game::placeItemOnTile(const Position& position, Item item)
{
	m_decay.prepare(item); // the decay id goes onto the tile with the item
	if (!g_map.getOrCreateTile(position).addItemStacked(item, m_items, MAX_ITEMS_PER_TILE)) {
		return false;
	}
	m_decay.track(item, DecayHolder::onTile(position), now());
	return true;
}

void Game::trackCarriedItem(Player& player, Item& item)
{
	m_decay.track(item, DecayHolder::carriedBy(player.id()), now());
}

void Game::startCarriedDecay(Player& player)
{
	for (size_t slot = 0; slot < player.inventory.slotCount(); ++slot) {
		if (std::optional<Item> item = player.inventory.slot(slot)) {
			trackCarriedItem(player, *item);
			player.inventory.setSlot(slot, std::move(item));
		}
	}
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (std::optional<Item> item = player.equipment.slot(EquipSlot(slot))) {
			trackCarriedItem(player, *item);
			player.equipment.setSlot(EquipSlot(slot), std::move(item));
		}
	}
}

void Game::pauseCarriedDecay(Player& player)
{
	for (size_t slot = 0; slot < player.inventory.slotCount(); ++slot) {
		if (std::optional<Item> item = player.inventory.slot(slot); item && item->decayId) {
			m_decay.pause(*item, now());
			player.inventory.setSlot(slot, std::move(item));
		}
	}
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (std::optional<Item> item = player.equipment.slot(EquipSlot(slot)); item && item->decayId) {
			m_decay.pause(*item, now());
			player.equipment.setSlot(EquipSlot(slot), std::move(item));
		}
	}
}

std::optional<Item> Game::decayedForm(const Item& item) const
{
	const ItemType* type = m_items.get(item.typeId);
	const ItemType* target = type ? m_items.get(type->decayTo) : nullptr;
	if (!target) {
		return std::nullopt; // decayTo 0: the item disappears
	}
	Item next = item; // count, action id, transition and properties stay
	next.typeId = target->id;
	next.count = std::clamp<uint16_t>(next.count, 1, target->maxStack);
	next.decayId = 0;
	next.decayRemaining = 0;
	return next;
}

// A decay task ran: find the instance at its holder and replace it with its decayed form (or remove it). The new
// form starts its own decay when its type decays too.
void Game::onItemDecayed(uint32_t decayId, const DecayHolder& holder)
{
	const auto hasDecayId = [decayId](const std::optional<Item>& item) { return item && item->decayId == decayId; };
	if (holder.kind == DecayHolder::Kind::Tile) {
		Tile* tile = g_map.getTile(holder.position);
		const auto found = tile ? std::find_if(tile->items().begin(), tile->items().end(),
		                                       [decayId](const Item& item) { return item.decayId == decayId; })
		                        : std::vector<Item>::const_iterator{};
		if (!tile || found == tile->items().end()) {
			log::debug("Decay {}: the item is no longer at {}", decayId, holder.position.str());
			return;
		}
		const size_t index = size_t(found - tile->items().begin());
		std::optional<Item> next = decayedForm(*found);
		const ItemType* oldType = m_items.get(found->typeId);
		const ItemType* newType = next ? m_items.get(next->typeId) : nullptr;
		if (next && oldType && newType && oldType->kind == newType->kind) {
			m_decay.track(*next, holder, now());
			tile->itemsMutable()[index] = std::move(*next); // same layer: keeps its place in the stack
		} else {
			tile->removeItem(index);
			if (next) {
				m_decay.track(*next, holder, now());
				tile->addItem(*next, m_items);
			}
		}
		sendTileUpdate(holder.position);
		return;
	}
	Player* player = getPlayer(holder.playerId);
	if (!player) {
		return;
	}
	for (size_t slot = 0; slot < player->inventory.slotCount(); ++slot) {
		if (hasDecayId(player->inventory.slot(slot))) {
			std::optional<Item> next = decayedForm(*player->inventory.slot(slot));
			if (next) {
				trackCarriedItem(*player, *next);
			}
			player->inventory.setSlot(slot, std::move(next));
			sendInventorySlot(*player, slot);
			return;
		}
	}
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (hasDecayId(player->equipment.slot(EquipSlot(slot)))) {
			std::optional<Item> next = decayedForm(*player->equipment.slot(EquipSlot(slot)));
			if (next) {
				trackCarriedItem(*player, *next);
			}
			player->equipment.setSlot(EquipSlot(slot), std::move(next));
			equipmentChanged(*player, EquipSlot(slot));
			return;
		}
	}
	log::debug("Decay {}: player {} no longer carries the item", decayId, player->name());
}

bool Game::removeItem(const Position& position, uint16_t typeId, uint16_t count)
{
	Tile* tile = g_map.getTile(position);
	if (!tile || tile->removeItemsOfType(typeId, count) == 0) {
		return false;
	}
	sendTileUpdate(position);
	return true;
}

// ------------------------------------------------------------------ inventory / equipment messages

void Game::sendInventory(Player& player)
{
	auto outgoingMessage = message(ServerOp::InventoryContent);
	outgoingMessage.addByte(static_cast<uint8_t>(player.inventory.slotCount()));
	for (size_t slot = 0; slot < player.inventory.slotCount(); ++slot) {
		const auto& item = player.inventory.slot(slot);
		outgoingMessage.add<uint16_t>(item ? item->typeId : uint16_t(0));
		outgoingMessage.add<uint16_t>(item ? item->count : uint16_t(0));
	}
	player.send(std::move(outgoingMessage));
}

void Game::sendInventorySlot(Player& player, size_t slot)
{
	const auto& item = player.inventory.slot(slot);
	auto outgoingMessage = message(ServerOp::InventorySlot);
	outgoingMessage.addByte(static_cast<uint8_t>(slot));
	outgoingMessage.add<uint16_t>(item ? item->typeId : uint16_t(0));
	outgoingMessage.add<uint16_t>(item ? item->count : uint16_t(0));
	player.send(std::move(outgoingMessage));
}

void Game::sendEquipment(Player& player)
{
	auto outgoingMessage = message(ServerOp::EquipmentContent);
	outgoingMessage.addByte(static_cast<uint8_t>(EQUIP_SLOT_COUNT));
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		const auto& item = player.equipment.slot(static_cast<EquipSlot>(slot));
		outgoingMessage.add<uint16_t>(item ? item->typeId : uint16_t(0));
		outgoingMessage.add<uint16_t>(item ? item->count : uint16_t(0));
	}
	player.send(std::move(outgoingMessage));
}

void Game::sendEquipmentSlot(Player& player, EquipSlot slot)
{
	const auto& item = player.equipment.slot(slot);
	auto outgoingMessage = message(ServerOp::EquipmentSlot);
	outgoingMessage.addByte(static_cast<uint8_t>(slot));
	outgoingMessage.add<uint16_t>(item ? item->typeId : uint16_t(0));
	outgoingMessage.add<uint16_t>(item ? item->count : uint16_t(0));
	player.send(std::move(outgoingMessage));
}

// ------------------------------------------------------------------ stats

// Sums the attributes of the worn items; max health and walking speed follow.
void Game::recalculateStats(Player& player)
{
	EquipmentBonus bonus;
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		const auto& item = player.equipment.slot(static_cast<EquipSlot>(slot));
		const ItemType* type = item ? m_items.get(item->typeId) : nullptr;
		if (!type || type->attributes.slot != static_cast<EquipSlot>(slot)) {
			continue; // only items worn in their own slot count
		}
		const ItemAttributes& attributes = type->attributes;
		bonus.attack += attributes.attack;
		bonus.defense += attributes.defense;
		bonus.armor += attributes.armor;
		bonus.maxHealth += attributes.maxHealth;
		bonus.speed += attributes.speed;
	}
	player.bonus = bonus;
	player.maxHealth = std::max(1, maxHealthForLevel(player.level) + bonus.maxHealth);
	player.health = std::min(player.health, player.maxHealth);
	player.maxMana = std::max(0, maxManaForLevel(player.level));
	player.mana = std::clamp(player.mana, 0, player.maxMana);
	const int speedPercent = std::max(10, 100 + bonus.speed);
	player.info.stepMilliseconds = uint16_t(std::clamp(m_config.playerStepMilliseconds * 100 / speedPercent, 50, 5000));
}

void Game::equipmentChanged(Player& player, EquipSlot slot)
{
	const uint8_t previousHealthPercent = player.info.health;
	recalculateStats(player);
	player.info.health = player.healthPercent();
	sendEquipmentSlot(player, slot);
	sendPlayerStats(player);
	if (player.info.health != previousHealthPercent) {
		sendCreatureHealth(player);
	}
	scheduleRegen(player, now()); // a bigger health pool may have left the player wounded
}

// ------------------------------------------------------------------ items for scripts

uint16_t Game::putIntoInventory(Player& player, const Item& item, std::optional<uint8_t> preferred)
{
	Item placing = item;
	m_decay.prepare(placing); // decaying items never stack: they go into one slot whole, or not at all
	uint16_t remaining = preferred && player.inventory.isValidSlot(*preferred)
	                         ? player.inventory.addToSlot(*preferred, placing, m_items)
	                         : placing.count;
	if (remaining > 0) {
		Item rest = placing;
		rest.count = remaining;
		remaining = player.inventory.add(rest, m_items);
	}
	if (remaining < placing.count) {
		trackCarriedItem(player, placing);
	}
	return remaining;
}

uint16_t Game::giveItem(Player& player, const Item& item)
{
	const uint16_t remaining = putIntoInventory(player, item, std::nullopt);
	if (remaining > 0) {
		Item rest = item;
		rest.count = remaining;
		addItem(player.position, rest);
	}
	sendInventory(player);
	return uint16_t(item.count - remaining);
}

uint32_t Game::itemCount(const Player& player, uint16_t typeId) const
{
	uint32_t total = 0;
	for (size_t slot = 0; slot < player.inventory.slotCount(); ++slot) {
		if (const auto& item = player.inventory.slot(slot); item && item->typeId == typeId) {
			total += item->count;
		}
	}
	return total;
}

bool Game::takeItem(Player& player, uint16_t typeId, uint16_t count)
{
	if (itemCount(player, typeId) < count) {
		return false;
	}
	for (size_t slot = player.inventory.slotCount(); slot-- > 0 && count > 0;) {
		const auto& item = player.inventory.slot(slot);
		if (!item || item->typeId != typeId) {
			continue;
		}
		const uint16_t taken = std::min(count, item->count);
		player.inventory.take(slot, taken);
		count = uint16_t(count - taken);
		sendInventorySlot(player, slot);
	}
	return true;
}

bool Game::removeInventoryItem(Player& player, uint8_t slot, uint16_t count)
{
	if (!player.inventory.isValidSlot(slot) || !player.inventory.slot(slot) ||
	    player.inventory.slot(slot)->count < count) {
		return false;
	}
	player.inventory.take(slot, count);
	sendInventorySlot(player, slot);
	return true;
}

// ------------------------------------------------------------------ moving items

std::optional<Item> Game::peekItem(Player& player, const ItemLocation& from)
{
	switch (from.type) {
		case ItemLocationType::Inventory:
			return player.inventory.isValidSlot(from.slot) ? player.inventory.slot(from.slot) : std::nullopt;
		case ItemLocationType::Equipment:
			return isValidEquipSlot(from.slot) ? player.equipment.slot(static_cast<EquipSlot>(from.slot))
			                                   : std::nullopt;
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
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	const std::optional<Item> moving = peekItem(*player, from);
	if (!moving || !m_scripts->callbackMoveItem(*player, *moving, requestedCount(count, moving->count), from, to)) {
		return;
	}
	if (!(player = getPlayer(playerId))) {
		return;
	}
	if (to.type == ItemLocationType::Equipment) {
		if (from.type != ItemLocationType::Equipment || from.slot != to.slot) {
			equipItem(*player, from, static_cast<EquipSlot>(to.slot));
		}
		return;
	}
	if (from.type == ItemLocationType::Equipment) {
		unequipItem(*player, static_cast<EquipSlot>(from.slot), to);
		return;
	}
	const bool fromInventory = from.type == ItemLocationType::Inventory;
	const bool toInventory = to.type == ItemLocationType::Inventory;
	if (fromInventory && toInventory) {
		moveInventoryItem(*player, from.slot, to.slot, count);
	} else if (toInventory) {
		pickUpItem(*player, from, to.slot, count);
	} else if (fromInventory) {
		dropItem(*player, from.slot, to.position, count);
	} else {
		moveWorldItem(*player, from, to.position, count);
	}
}

void Game::moveInventoryItem(Player& player, uint8_t from, uint8_t to, uint16_t count)
{
	if (!player.inventory.isValidSlot(from) || !player.inventory.isValidSlot(to)) {
		return;
	}
	if (player.inventory.move(from, to, count, m_items) == InventoryMove::Failed) {
		sendTextMessage(player, "You cannot put that there.", MessageType::Warning);
		return;
	}
	sendInventorySlot(player, from);
	sendInventorySlot(player, to);
}

std::optional<size_t> Game::takeableItemIndex(Player& player, const ItemLocation& from)
{
	if (from.position.z != player.position.z || !from.position.isAdjacent(player.position)) {
		sendTextMessage(player, "You are too far away.", MessageType::Warning);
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
	sendTextMessage(player, "You cannot move this.", MessageType::Warning);
	return std::nullopt;
}

// Same floor, within THROW_RANGE, visible and a tile items can lie on.
bool Game::canThrowTo(Player& player, const Position& to)
{
	if (to.z != player.position.z || chebyshevDistance(to, player.position) > THROW_RANGE ||
	    !hasLineOfSight(player.position, to)) {
		sendTextMessage(player, "You cannot throw there.", MessageType::Warning);
		return false;
	}
	const Tile* tile = g_map.getTile(to);
	if (!tile || !tile->hasGround(m_items) || tile->hasBlockingItem(m_items)) {
		sendTextMessage(player, "There is no room.", MessageType::Warning);
		return false;
	}
	return true;
}

// World -> inventory: into the slot when it fits there, the rest into any stack or free slot.
void Game::pickUpItem(Player& player, const ItemLocation& from, uint8_t toSlot, uint16_t count)
{
	const auto index = takeableItemIndex(player, from);
	if (!index) {
		return;
	}
	Tile* tile = g_map.getTile(from.position);
	Item moving = tile->items()[*index];
	moving.count = requestedCount(count, moving.count);
	const uint16_t remaining = putIntoInventory(player, moving, toSlot);
	const uint16_t placed = uint16_t(moving.count - remaining);
	if (placed == 0) {
		sendTextMessage(player, "You have no room for this.", MessageType::Warning);
		return;
	}
	tile->removeItemCount(*index, placed);
	sendTileUpdate(from.position);
	sendInventory(player);
}

// Inventory -> world.
void Game::dropItem(Player& player, uint8_t fromSlot, const Position& to, uint16_t count)
{
	if (!player.inventory.isValidSlot(fromSlot) || !player.inventory.slot(fromSlot) || !canThrowTo(player, to)) {
		return;
	}
	const uint16_t stackSize = player.inventory.slot(fromSlot)->count;
	std::optional<Item> moving = player.inventory.take(fromSlot, requestedCount(count, stackSize));
	if (!placeItemOnTile(to, *moving)) {
		player.inventory.addToSlot(fromSlot, *moving,
		                           m_items); // the slot still holds the rest or is empty: always fits
		sendTextMessage(player, "There is no room.", MessageType::Warning);
		return;
	}
	sendTileUpdate(to);
	sendInventorySlot(player, fromSlot);
}

// World -> world (pushing / throwing items around).
void Game::moveWorldItem(Player& player, const ItemLocation& from, const Position& to, uint16_t count)
{
	if (from.position == to) {
		return;
	}
	const auto index = takeableItemIndex(player, from);
	if (!index || !canThrowTo(player, to)) {
		return;
	}
	Tile* source = g_map.getTile(from.position);
	Item moving = source->items()[*index];
	moving.count = requestedCount(count, moving.count);
	if (!placeItemOnTile(to, moving)) {
		sendTextMessage(player, "There is no room.", MessageType::Warning);
		return;
	}
	source->removeItemCount(*index, moving.count);
	sendTileUpdate(from.position);
	sendTileUpdate(to);
}

// ------------------------------------------------------------------ equipment

bool Game::canEquip(Player& player, const Item& item, EquipSlot slot, bool tellPlayer)
{
	const ItemType* type = m_items.get(item.typeId);
	if (type && type->attributes.slot == slot) {
		return true;
	}
	if (tellPlayer) {
		sendTextMessage(player, "You cannot dress this object there.", MessageType::Warning);
	}
	return false;
}

// Inventory or world -> equipment slot (the whole stack). An item already worn there goes to the source
// inventory slot (a swap) or, for items picked up from the world, anywhere in the inventory.
void Game::equipItem(Player& player, const ItemLocation& from, EquipSlot slot)
{
	const uint32_t id = player.id();
	std::optional<Item> item;
	std::optional<size_t> worldIndex;
	if (from.type == ItemLocationType::Inventory) {
		if (player.inventory.isValidSlot(from.slot)) {
			item = player.inventory.slot(from.slot);
		}
	} else if (from.type == ItemLocationType::World) {
		worldIndex = takeableItemIndex(player, from);
		if (worldIndex) {
			item = g_map.getTile(from.position)->items()[*worldIndex];
		}
	}
	if (!item || !canEquip(player, *item, slot, true)) {
		return;
	}
	const std::optional<Item> worn = player.equipment.slot(slot);
	if (worn && !m_scripts->callbackDeEquip(player, *worn, slot)) {
		return;
	}
	if (!getPlayer(id) || !m_scripts->callbackEquip(player, *item, slot) || !getPlayer(id)) {
		return;
	}
	if (from.type == ItemLocationType::Inventory) {
		if (!player.inventory.slot(from.slot) || !(*player.inventory.slot(from.slot) == *item)) {
			return; // a script changed the inventory meanwhile
		}
		player.inventory.setSlot(from.slot, worn); // swap (or empty the slot)
		sendInventorySlot(player, from.slot);
	} else {
		Tile* tile = g_map.getTile(from.position);
		if (!tile || *worldIndex >= tile->items().size() || !(tile->items()[*worldIndex] == *item)) {
			return;
		}
		if (worn && putIntoInventory(player, *worn, std::nullopt) > 0) {
			sendInventory(player);
			sendTextMessage(player, "You have no room for the item you are wearing there.", MessageType::Warning);
			return;
		}
		tile->removeItemCount(*worldIndex, item->count);
		sendTileUpdate(from.position);
		sendInventory(player);
	}
	trackCarriedItem(player, *item);
	player.equipment.setSlot(slot, item);
	equipmentChanged(player, slot);
}

// Equipment slot -> inventory slot (or any free one) or the world.
void Game::unequipItem(Player& player, EquipSlot slot, const ItemLocation& to)
{
	const uint32_t id = player.id();
	const std::optional<Item> worn = player.equipment.slot(slot);
	if (!worn || to.type == ItemLocationType::Equipment) {
		return;
	}
	if (to.type == ItemLocationType::World && !canThrowTo(player, to.position)) {
		return;
	}
	if (!m_scripts->callbackDeEquip(player, *worn, slot) || !getPlayer(id) || !(player.equipment.slot(slot) == worn)) {
		return;
	}
	if (to.type == ItemLocationType::World) {
		if (!placeItemOnTile(to.position, *worn)) {
			sendTextMessage(player, "There is no room.", MessageType::Warning);
			return;
		}
		sendTileUpdate(to.position);
	} else {
		// the whole stack must fit, otherwise nothing moves
		Inventory trial = player.inventory;
		const auto preferred = player.inventory.isValidSlot(to.slot) ? std::optional<uint8_t>(to.slot) : std::nullopt;
		if (putIntoInventory(player, *worn, preferred) > 0) {
			player.inventory = std::move(trial);
			sendTextMessage(player, "You have no room for this.", MessageType::Warning);
			return;
		}
		sendInventory(player);
	}
	player.equipment.setSlot(slot, std::nullopt);
	equipmentChanged(player, slot);
}

// ------------------------------------------------------------------ using items of the inventory / equipment

void Game::playerUseItem(uint32_t playerId, const ItemLocation& location)
{
	Player* player = getPlayer(playerId);
	if (!player || location.type == ItemLocationType::World) {
		return;
	}
	const std::optional<Item> item = peekItem(*player, location);
	if (!item) {
		return;
	}
	if (m_scripts->onUse(*player, *item, std::nullopt, location)) {
		return;
	}
	if (!(player = getPlayer(playerId))) {
		return;
	}
	if (location.type == ItemLocationType::Equipment) {
		unequipItem(*player, static_cast<EquipSlot>(location.slot),
		            ItemLocation::inventory(UINT8_MAX)); // any free slot
		return;
	}
	const ItemType* type = m_items.get(item->typeId);
	if (type && type->attributes.slot) {
		equipItem(*player, location, *type->attributes.slot);
		return;
	}
	sendTextMessage(*player, lookText(*player, *item, std::nullopt), MessageType::Look);
}

} // namespace g2d
