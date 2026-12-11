#include "EditorDocument.h"

#include "Protocol/Protocol.h"
#include "Map/MapIO.h"

#include <algorithm>

namespace g2d {

void EditorDocument::newMap(const std::string& id, const std::string& name, uint16_t fillWidth, uint16_t fillHeight,
                            uint16_t fillGround, uint8_t z)
{
	map.clear();
	map.id = id;
	map.name = name;
	map.spawn = {uint16_t(fillWidth / 2), uint16_t(fillHeight / 2), z};
	map.metadata = nlohmann::json::object();
	map.tilesets.clear();
	for (const ItemType* itemType : m_types.all()) { // the sheets item sprites come from
		const std::string& sheetName = itemType->sprite.sheet;
		if (std::find(map.tilesets.begin(), map.tilesets.end(), sheetName) == map.tilesets.end()) {
			map.tilesets.push_back(sheetName);
		}
	}
	if (fillGround && m_types.get(fillGround)) {
		for (uint16_t x = 0; x < fillWidth; ++x) {
			for (uint16_t y = 0; y < fillHeight; ++y) {
				map.getOrCreateTile({x, y, z}).addItem(Item(fillGround), m_types);
			}
		}
	}
	m_undo.clear();
	m_redo.clear();
	path.clear();
	dirty = true;
}

bool EditorDocument::load(const std::filesystem::path& file, std::string& error)
{
	Map loaded;
	if (!loadMap(file, loaded, m_types, error)) {
		return false;
	}
	loaded.loadAllChunks(); // the editor works on the whole world in memory
	map.clear();
	map.id = loaded.id;
	map.name = loaded.name;
	for (ChunkKey chunk : loaded.permanentChunks()) {
		map.setChunkPermanent(chunk, true);
	}
	map.spawn = loaded.spawn;
	map.tilesets = loaded.tilesets;
	map.metadata = loaded.metadata;
	loaded.forEachTile([&](const Tile& loadedTile) {
		Tile& tile = map.getOrCreateTile(loadedTile.position());
		tile.flags = loadedTile.flags;
		tile.itemsMutable() = loadedTile.items();
	});
	path = file;
	m_undo.clear();
	m_redo.clear();
	dirty = false;
	return true;
}

bool EditorDocument::save(const std::filesystem::path& file, std::string& error)
{
	if (!saveMap(file, map, error)) {
		return false;
	}
	path = file;
	dirty = false;
	return true;
}

EditorDocument::TileState EditorDocument::capture(const Position& position) const
{
	TileState state;
	if (const Tile* tile = map.getTile(position)) {
		state.exists = true;
		state.items = tile->items();
		state.flags = tile->flags;
	}
	return state;
}

void EditorDocument::apply(const Position& position, const TileState& state)
{
	if (!state.exists) {
		map.removeTile(position);
		return;
	}
	Tile& tile = map.getOrCreateTile(position);
	tile.itemsMutable() = state.items;
	tile.flags = state.flags;
}

void EditorDocument::begin(const std::string& label)
{
	if (m_depth++ == 0) {
		m_current = Op{label, {}};
		m_touched.clear();
	}
}

void EditorDocument::end()
{
	if (m_depth == 0 || --m_depth > 0) {
		return;
	}
	Op operation = std::move(*m_current);
	m_current.reset();
	for (auto& change : operation.changes) {
		change.after = capture(change.position);
	}
	std::erase_if(operation.changes, [](const Change& change) { return change.before == change.after; });
	if (operation.changes.empty()) {
		return;
	}
	m_undo.push_back(std::move(operation));
	if (m_undo.size() > MAX_UNDO) {
		m_undo.erase(m_undo.begin());
	}
	m_redo.clear();
	dirty = true;
}

void EditorDocument::autoBegin()
{
	m_automaticOperation = m_depth == 0;
	if (m_automaticOperation) {
		begin("edit");
	}
}
void EditorDocument::autoEnd()
{
	if (m_automaticOperation) {
		m_automaticOperation = false;
		end();
	}
}

Tile* EditorDocument::touch(const Position& position, bool create)
{
	if (!Map::isValidPosition(position)) {
		return nullptr;
	}
	if (m_current && !m_touched.count(position)) {
		m_touched[position] = m_current->changes.size();
		m_current->changes.push_back({position, capture(position), {}});
	}
	return create ? &map.getOrCreateTile(position) : map.getTile(position);
}

bool EditorDocument::placeItem(const Position& position, const Item& item)
{
	const ItemType* type = m_types.get(item.typeId);
	if (!type || !Map::isValidPosition(position)) {
		return false;
	}
	if (const Tile* tile = map.getTile(position)) {
		if (tile->items().size() >= MAX_ITEMS_PER_TILE) {
			return false;
		}
		for (auto& existing : tile->items()) { // do not stack the same item twice in one layer while dragging
			const ItemType* existingType = m_types.get(existing.typeId);
			if (existing.typeId == item.typeId && existingType && existingType->kind == type->kind) {
				return false;
			}
		}
	}
	autoBegin();
	touch(position, true)->addItem(item, m_types);
	autoEnd();
	return true;
}

bool EditorDocument::removeTopItem(const Position& position)
{
	const Tile* tile = map.getTile(position);
	if (!tile || tile->items().empty()) {
		return false;
	}
	return removeItemAt(position, tile->items().size() - 1);
}

bool EditorDocument::removeItemAt(const Position& position, size_t index)
{
	const Tile* tile = map.getTile(position);
	if (!tile || index >= tile->items().size()) {
		return false;
	}
	autoBegin();
	Tile* touched = touch(position, false);
	touched->removeItem(index);
	if (touched->items().empty() && touched->flags == 0) {
		map.removeTile(position);
	}
	autoEnd();
	return true;
}

bool EditorDocument::shiftItem(const Position& position, size_t index, int delta)
{
	Tile* tile = map.getTile(position);
	if (!tile) {
		return false;
	}
	Tile copy = *tile;
	if (!copy.shiftItem(index, delta, m_types)) {
		return false;
	}
	autoBegin();
	touch(position, false)->shiftItem(index, delta, m_types);
	autoEnd();
	return true;
}

bool EditorDocument::replaceItem(const Position& position, size_t index, const Item& item)
{
	const Tile* tile = map.getTile(position);
	if (!tile || index >= tile->items().size() || tile->items()[index].typeId != item.typeId) {
		return false;
	}
	if (tile->items()[index] == item) {
		return false;
	}
	autoBegin();
	touch(position, false)->itemsMutable()[index] = item;
	autoEnd();
	return true;
}

bool EditorDocument::setFlags(const Position& position, uint8_t flags)
{
	if (!Map::isValidPosition(position)) {
		return false;
	}
	const Tile* tile = map.getTile(position);
	if ((tile ? tile->flags : 0) == flags) {
		return false;
	}
	autoBegin();
	touch(position, true)->flags = flags;
	autoEnd();
	return true;
}

bool EditorDocument::clearTile(const Position& position)
{
	if (!map.getTile(position)) {
		return false;
	}
	autoBegin();
	touch(position, false);
	map.removeTile(position);
	autoEnd();
	return true;
}

void EditorDocument::setChunkPermanent(ChunkKey chunk, bool permanent)
{
	if (map.isChunkPermanent(chunk) != permanent) {
		map.setChunkPermanent(chunk, permanent);
		dirty = true;
	}
}

bool EditorDocument::undo()
{
	if (m_undo.empty() || m_depth) {
		return false;
	}
	Op operation = std::move(m_undo.back());
	m_undo.pop_back();
	for (auto reverseChange = operation.changes.rbegin(); reverseChange != operation.changes.rend(); ++reverseChange) {
		apply(reverseChange->position, reverseChange->before);
	}
	m_redo.push_back(std::move(operation));
	dirty = true;
	return true;
}

bool EditorDocument::redo()
{
	if (m_redo.empty() || m_depth) {
		return false;
	}
	Op operation = std::move(m_redo.back());
	m_redo.pop_back();
	for (auto& change : operation.changes) {
		apply(change.position, change.after);
	}
	m_undo.push_back(std::move(operation));
	dirty = true;
	return true;
}

void EditorDocument::copy(int minX, int minY, int maxX, int maxY, int z)
{
	m_clipboard.clear();
	if (minX > maxX) {
		std::swap(minX, maxX);
	}
	if (minY > maxY) {
		std::swap(minY, maxY);
	}
	for (int x = std::max(0, minX); x <= maxX; ++x) {
		for (int y = std::max(0, minY); y <= maxY; ++y) {
			if (const Tile* tile = map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)})) {
				m_clipboard.push_back({x - minX, y - minY, tile->items(), tile->flags});
			}
		}
	}
}

void EditorDocument::erase(int minX, int minY, int maxX, int maxY, int z)
{
	if (minX > maxX) {
		std::swap(minX, maxX);
	}
	if (minY > maxY) {
		std::swap(minY, maxY);
	}
	begin("delete");
	for (int x = std::max(0, minX); x <= maxX; ++x) {
		for (int y = std::max(0, minY); y <= maxY; ++y) {
			clearTile({uint16_t(x), uint16_t(y), uint8_t(z)});
		}
	}
	end();
}

void EditorDocument::cut(int minX, int minY, int maxX, int maxY, int z)
{
	copy(minX, minY, maxX, maxY, z);
	erase(minX, minY, maxX, maxY, z);
}

void EditorDocument::paste(const Position& at)
{
	if (m_clipboard.empty()) {
		return;
	}
	begin("paste");
	for (auto& clipTile : m_clipboard) {
		const int x = at.x + clipTile.deltaX, y = at.y + clipTile.deltaY;
		if (x > 0xFFFF || y > 0xFFFF) {
			continue;
		}
		const Position position{uint16_t(x), uint16_t(y), at.z};
		if (!Map::isValidPosition(position)) {
			continue;
		}
		Tile* tile = touch(position, true);
		tile->itemsMutable() = clipTile.items;
		tile->flags = clipTile.flags;
	}
	end();
}

std::vector<std::string> EditorDocument::validate() const
{
	std::vector<std::string> out;
	bool spawnOk = false;
	if (const Tile* tile = map.getTile(map.spawn)) {
		spawnOk = tile->isWalkable(m_types);
	}
	if (!spawnOk) {
		out.push_back("Spawn " + map.spawn.str() + " is not walkable");
	}
	map.forEachTile([&](const Tile& tile) {
		// tiles without ground (floating decorations) are allowed
		for (auto& item : tile.items()) {
			if (!m_types.get(item.typeId)) {
				out.push_back(tile.position().str() + ": unknown item " + std::to_string(item.typeId));
			}
			if (!item.transition) {
				continue;
			}
			const std::optional<Position> target = transitionTarget(*item.transition, tile.position());
			if (!target) {
				out.push_back(tile.position().str() + ": ladder on the top floor leads nowhere");
				continue;
			}
			const Tile* destinationTile = map.getTile(*target);
			if (!destinationTile || !destinationTile->isWalkable(m_types)) {
				out.push_back(tile.position().str() + ": transition target " + target->str() + " is not walkable");
			} else if (destinationTile->transitionItem() &&
			           transitionTriggersOnStep(destinationTile->transitionItem()->transition->type)) {
				out.push_back(tile.position().str() + ": transition target " + target->str() +
				              " is itself a transition (loop)");
			}
		}
	});
	std::sort(out.begin(), out.end());
	return out;
}

} // namespace g2d
