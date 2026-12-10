#include "Map/Map.h"

#include <algorithm>

namespace g2d {

Map::~Map() = default;

Map::Chunk* Map::findChunk(ChunkKey chunk) const
{
	if (auto found = m_chunks.find(chunk); found != m_chunks.end()) {
		return found->second.get();
	}
	if (!m_chunkSource || !m_chunkSource->hasChunk(chunk)) {
		return nullptr;
	}
	// Register first: the source fills the chunk through getOrCreateTile, which must find it loaded.
	Chunk* loaded = m_chunks.emplace(chunk, std::make_unique<Chunk>()).first->second.get();
	m_chunkSource->loadChunk(chunk, const_cast<Map&>(*this));
	return loaded;
}

std::unique_ptr<Tile>* Map::findTileSlot(const Position& position) const
{
	if (!isValidPosition(position)) {
		return nullptr;
	}
	Chunk* chunk = findChunk(chunkKeyOf(position));
	if (!chunk || !chunk->floors[position.z]) {
		return nullptr;
	}
	return &(*chunk->floors[position.z])[slotOf(position)];
}

Tile* Map::getTile(const Position& position)
{
	auto* slot = findTileSlot(position);
	return slot ? slot->get() : nullptr;
}

const Tile* Map::getTile(const Position& position) const
{
	auto* slot = findTileSlot(position);
	return slot ? slot->get() : nullptr;
}

Tile& Map::getOrCreateTile(const Position& position)
{
	const Position clamped{position.x, position.y, uint8_t(std::min<int>(position.z, MAX_Z))};
	const ChunkKey key = chunkKeyOf(clamped);
	Chunk* chunk = findChunk(key);
	if (!chunk) {
		chunk = m_chunks.emplace(key, std::make_unique<Chunk>()).first->second.get();
	}
	auto& floor = chunk->floors[clamped.z];
	if (!floor) {
		floor = std::make_unique<FloorTiles>();
	}
	auto& tile = (*floor)[slotOf(clamped)];
	if (!tile) {
		tile = std::make_unique<Tile>(clamped);
		++m_tileCount;
	}
	return *tile;
}

bool Map::removeTile(const Position& position)
{
	auto* slot = findTileSlot(position);
	if (!slot || !*slot) {
		return false;
	}
	slot->reset();
	--m_tileCount;
	return true;
}

void Map::clear()
{
	m_chunks.clear();
	m_creatureCells.clear();
	m_permanentChunks.clear();
	m_chunkSource.reset();
	m_tileCount = 0;
}

void Map::setChunkSource(std::unique_ptr<ChunkSource> source) { m_chunkSource = std::move(source); }

void Map::loadChunk(ChunkKey chunk) const { findChunk(chunk); }

void Map::loadAllChunks() const
{
	if (m_chunkSource) {
		for (ChunkKey chunk : m_chunkSource->chunkKeys()) {
			findChunk(chunk);
		}
	}
}

void Map::setChunkPermanent(ChunkKey chunk, bool permanent)
{
	if (permanent) {
		m_permanentChunks.insert(chunk);
		loadChunk(chunk);
	} else {
		m_permanentChunks.erase(chunk);
	}
}

void Map::markChunksActive(int x0, int y0, int x1, int y1, Clock::time_point now) const
{
	for (int chunkXIndex = std::max(0, x0) >> CHUNK_BITS; chunkXIndex <= (std::max(0, x1) >> CHUNK_BITS);
	     ++chunkXIndex) {
		for (int chunkYIndex = std::max(0, y0) >> CHUNK_BITS; chunkYIndex <= (std::max(0, y1) >> CHUNK_BITS);
		     ++chunkYIndex) {
			if (auto found = m_chunks.find(chunkKey(chunkXIndex, chunkYIndex)); found != m_chunks.end()) {
				found->second->lastActive = now;
			}
		}
	}
}

bool Map::chunkHasCreatures(ChunkKey chunk) const
{
	const int firstX = chunkX(chunk) << CHUNK_BITS, firstY = chunkY(chunk) << CHUNK_BITS;
	bool found = false;
	forEachCreatureIn(firstX, firstY, firstX + CHUNK_SIZE - 1, firstY + CHUNK_SIZE - 1, 0, MAX_Z,
	                  [&](uint32_t) { found = true; });
	return found;
}

size_t Map::unloadIdleChunks(Clock::time_point now, Clock::duration idleDelay)
{
	std::vector<ChunkKey> idleChunks;
	for (const auto& [key, chunk] : m_chunks) {
		if (!isChunkPermanent(key) && now - chunk->lastActive >= idleDelay && !chunkHasCreatures(key)) {
			idleChunks.push_back(key);
		}
	}
	for (ChunkKey key : idleChunks) {
		auto node = m_chunks.extract(key);
		std::vector<const Tile*> tiles;
		node.mapped()->forEachTile([&](const Tile& tile) { tiles.push_back(&tile); });
		m_tileCount -= tiles.size();
		if (m_chunkSource) {
			m_chunkSource->storeChunk(key, tiles);
		}
	}
	return idleChunks.size();
}

std::vector<const Tile*> Map::sortedTiles() const
{
	std::vector<const Tile*> tiles;
	tiles.reserve(m_tileCount);
	forEachTile([&](const Tile& tile) { tiles.push_back(&tile); });
	std::sort(tiles.begin(), tiles.end(), [](const Tile* first, const Tile* second) {
		const auto& firstPosition = first->position();
		const auto& secondPosition = second->position();
		return std::tie(firstPosition.z, firstPosition.y, firstPosition.x) <
		       std::tie(secondPosition.z, secondPosition.y, secondPosition.x);
	});
	return tiles;
}

void Map::indexCreature(uint32_t creatureId, const Position& position)
{
	m_creatureCells[cellKey(position.x >> CELL_BITS, position.y >> CELL_BITS, position.z)].push_back(creatureId);
}

void Map::unindexCreature(uint32_t creatureId, const Position& position)
{
	auto found = m_creatureCells.find(cellKey(position.x >> CELL_BITS, position.y >> CELL_BITS, position.z));
	if (found == m_creatureCells.end()) {
		return;
	}
	auto& ids = found->second;
	ids.erase(std::remove(ids.begin(), ids.end(), creatureId), ids.end());
	if (ids.empty()) {
		m_creatureCells.erase(found);
	}
}

} // namespace g2d
