#include "Protocol/Protocol.h"

#include "Map/Viewport.h"

namespace g2d {

void writeCreature(NetworkMessage& message, const CreatureInfo& creature, bool known, uint32_t forget)
{
	if (known) {
		message.addByte(CREATURE_KNOWN);
		message.add<uint32_t>(creature.id);
	} else {
		message.addByte(CREATURE_UNKNOWN);
		message.add<uint32_t>(forget);
		message.add<uint32_t>(creature.id);
		message.addString(creature.name);
		message.addByte(static_cast<uint8_t>(creature.type));
	}
	message.add<uint16_t>(creature.outfit);
	message.addByte(static_cast<uint8_t>(creature.direction));
	message.add<uint16_t>(creature.stepMilliseconds);
	message.addByte(creature.health);
}

NetCreature readCreature(NetworkMessage& message)
{
	NetCreature netCreature;
	CreatureInfo& creature = netCreature.info;
	const uint8_t kind = message.getByte();
	if (kind == CREATURE_KNOWN) {
		netCreature.known = true;
		creature.id = message.get<uint32_t>();
	} else if (kind == CREATURE_UNKNOWN) {
		netCreature.forget = message.get<uint32_t>();
		creature.id = message.get<uint32_t>();
		creature.name = message.getString(64);
		const uint8_t type = message.getByte();
		if (type > 2) {
			throw ProtocolError("bad creature type");
		}
		creature.type = static_cast<CreatureType>(type);
	} else {
		throw ProtocolError("bad creature marker");
	}
	if (creature.id == 0) {
		throw ProtocolError("bad creature id");
	}
	creature.outfit = message.get<uint16_t>();
	const uint8_t direction = message.getByte();
	if (!isValidDirection(direction)) {
		throw ProtocolError("bad direction");
	}
	creature.direction = static_cast<Direction>(direction);
	creature.stepMilliseconds = message.get<uint16_t>();
	creature.health = message.getByte();
	if (creature.health > 100) {
		throw ProtocolError("bad health");
	}
	return netCreature;
}

void writeTileContent(NetworkMessage& message, const Tile& tile, const CreatureEncoder& creatures)
{
	const auto& items = tile.items();
	const size_t itemCount = std::min(items.size(), MAX_ITEMS_PER_TILE);
	message.addByte(static_cast<uint8_t>(itemCount));
	message.addByte(tile.flags);
	for (size_t i = 0; i < itemCount; ++i) {
		message.add<uint16_t>(items[i].typeId);
		message.add<uint16_t>(items[i].count);
		message.addByte(
		    uint8_t((items[i].transition ? NET_ITEM_TRANSITION : 0) | (items[i].actionId ? NET_ITEM_ACTION : 0)));
	}
	std::vector<const CreatureInfo*> sentCreatures;
	for (uint32_t id : tile.creatures()) {
		const CreatureInfo* creature = creatures.lookup ? creatures.lookup(id) : nullptr;
		if (creature && sentCreatures.size() < MAX_CREATURES_PER_TILE) {
			sentCreatures.push_back(creature);
		}
	}
	message.addByte(static_cast<uint8_t>(sentCreatures.size()));
	for (const CreatureInfo* creature : sentCreatures) {
		if (creatures.write) {
			creatures.write(message, *creature);
		} else {
			writeCreature(message, *creature, false);
		}
	}
}

// Tile body after its item count byte (the count doubles as the area marker in decodeArea).
static NetTile readTileBody(NetworkMessage& message, uint8_t itemCount)
{
	if (itemCount > MAX_ITEMS_PER_TILE) {
		throw ProtocolError("too many items on tile");
	}
	NetTile tile;
	tile.tileFlags = message.getByte();
	tile.items.resize(itemCount);
	for (auto& item : tile.items) {
		item.id = message.get<uint16_t>();
		item.count = message.get<uint16_t>();
		item.flags = message.getByte();
	}
	const uint8_t creatureCount = message.getByte();
	if (creatureCount > MAX_CREATURES_PER_TILE) {
		throw ProtocolError("too many creatures on tile");
	}
	for (uint8_t i = 0; i < creatureCount; ++i) {
		tile.creatures.push_back(readCreature(message));
	}
	return tile;
}

void writeItemLocation(NetworkMessage& message, const ItemLocation& location)
{
	message.addByte(static_cast<uint8_t>(location.type));
	if (location.type == ItemLocationType::World) {
		message.addPosition(location.position);
		message.add<uint16_t>(location.itemId);
	} else {
		message.addByte(location.slot);
	}
}

ItemLocation readItemLocation(NetworkMessage& message)
{
	ItemLocation location;
	const uint8_t type = message.getByte();
	if (type == uint8_t(ItemLocationType::World)) {
		location.type = ItemLocationType::World;
		location.position = message.getPosition();
		location.itemId = message.get<uint16_t>();
	} else if (type == uint8_t(ItemLocationType::Inventory) || type == uint8_t(ItemLocationType::Equipment)) {
		location.type = static_cast<ItemLocationType>(type);
		location.slot = message.getByte();
		if (location.type == ItemLocationType::Equipment && !isValidEquipSlot(location.slot)) {
			throw ProtocolError("bad equipment slot");
		}
	} else {
		throw ProtocolError("bad item location");
	}
	return location;
}

NetTile readTileContent(NetworkMessage& message) { return readTileBody(message, message.getByte()); }

static bool tileHasContent(const Tile* tile)
{
	return tile && (!tile->items().empty() || tile->hasCreatures() || tile->flags);
}

void encodeArea(NetworkMessage& message, const Map& map, int originX, int originY, int floor, int areaWidth,
                int areaHeight, const CreatureEncoder& creatures)
{
	uint32_t skip = 0;
	auto flush = [&] {
		while (skip > 0) {
			const uint16_t skipChunk = static_cast<uint16_t>(std::min<uint32_t>(skip, 0xFFFF));
			message.addByte(AREA_SKIP);
			message.add<uint16_t>(skipChunk);
			skip -= skipChunk;
		}
	};
	forEachAreaPosition(originX, originY, floor, areaWidth, areaHeight, [&](int x, int y, int tileFloor) {
		const Tile* tile = nullptr;
		if (x >= 0 && y >= 0 && x <= 0xFFFF && y <= 0xFFFF) {
			tile = map.getTile(Position{uint16_t(x), uint16_t(y), uint8_t(tileFloor)});
		}
		if (!tileHasContent(tile)) {
			++skip;
			return;
		}
		flush();
		writeTileContent(message, *tile, creatures);
	});
	flush();
}

void decodeArea(NetworkMessage& message, int originX, int originY, int floor, int areaWidth, int areaHeight,
                const std::function<void(const Position&, NetTile&&)>& onTile)
{
	uint32_t skip = 0;
	forEachAreaPosition(originX, originY, floor, areaWidth, areaHeight, [&](int x, int y, int tileFloor) {
		const bool valid = x >= 0 && y >= 0 && x <= MAX_COORDINATE && y <= MAX_COORDINATE;
		const Position position{uint16_t(valid ? x : 0), uint16_t(valid ? y : 0), uint8_t(tileFloor)};
		if (skip == 0) {
			// peek marker
			const uint8_t marker = message.getByte();
			if (marker == AREA_SKIP) {
				skip = message.get<uint16_t>();
				if (skip == 0) {
					throw ProtocolError("zero skip");
				}
			} else {
				// the marker was the item count of a non-empty tile
				NetTile tile = readTileBody(message, marker);
				if (valid) {
					onTile(position, std::move(tile));
				}
				return;
			}
		}
		--skip;
		if (valid) {
			onTile(position, NetTile{});
		}
	});
	if (skip != 0) {
		throw ProtocolError("area skip overflow");
	}
}

} // namespace g2d
