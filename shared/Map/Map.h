#pragma once
#include "Core/Position.h"
#include "Tile/Tile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

class Map;
using ChunkKey = uint32_t;

// Supplies the content of chunks that are not in memory and takes back the content of unloaded chunks.
// MapIO provides the JSON implementation; a map without a source keeps every chunk in memory.
class ChunkSource
{
public:
	virtual ~ChunkSource() = default;
	// Creates the tiles of the chunk in `map` (the chunk is already registered as loaded).
	virtual void loadChunk(ChunkKey chunk, Map& map) = 0;
	// Remembers the tiles of a chunk that is about to be removed from memory.
	virtual void storeChunk(ChunkKey chunk, const std::vector<const Tile*>& tiles) = 0;
	virtual bool hasChunk(ChunkKey chunk) const = 0;
	// Every chunk the source holds content for.
	virtual std::vector<ChunkKey> chunkKeys() const = 0;
};

// One logical, unbounded world (the whole 16-bit coordinate space on floors 0..MAX_Z).
// Tiles live in 32x32 chunks spanning all floors. Chunks are loaded on first access and can be
// unloaded when idle (unloadIdleChunks); permanent chunks are never unloaded automatically.
// Creature positions are additionally indexed in 16x16 cells for fast spectator queries.
class Map
{
public:
	using Clock = std::chrono::steady_clock;
	static constexpr int CHUNK_BITS = 5;
	static constexpr int CHUNK_SIZE = 1 << CHUNK_BITS;
	static constexpr int CELL_BITS = 4;
	static constexpr int FLOOR_COUNT = MAX_Z + 1;

	Map() = default;
	Map(const Map&) = delete;
	Map& operator=(const Map&) = delete;
	~Map();

	std::string id;
	std::string name;
	Position spawn{10, 10, SURFACE_Z};
	std::vector<std::string> tilesets; // sheet names used (informational, editor)
	nlohmann::json metadata = nlohmann::json::object();

	// Every x/y is inside the world; only the floor can be out of range.
	static bool isValidPosition(const Position& position) { return position.z <= MAX_Z; }

	Tile* getTile(const Position& position);
	const Tile* getTile(const Position& position) const;
	Tile& getOrCreateTile(const Position& position);
	bool removeTile(const Position& position);
	void clear();                                    // removes all tiles, chunks, the chunk source and permanent flags
	size_t tileCount() const { return m_tileCount; } // tiles of loaded chunks

	// --- chunks
	static ChunkKey chunkKeyOf(const Position& position)
	{
		return chunkKey(position.x >> CHUNK_BITS, position.y >> CHUNK_BITS);
	}
	static ChunkKey chunkKey(int chunkX, int chunkY) { return (ChunkKey(chunkX) << 16) | ChunkKey(chunkY & 0xFFFF); }
	static int chunkX(ChunkKey chunk) { return int(chunk >> 16); }
	static int chunkY(ChunkKey chunk) { return int(chunk & 0xFFFF); }

	void setChunkSource(std::unique_ptr<ChunkSource> source);
	bool isChunkLoaded(ChunkKey chunk) const { return m_chunks.contains(chunk); }
	size_t loadedChunkCount() const { return m_chunks.size(); }
	// Loads the chunk (if a source has it). Const because loading is invisible to readers.
	void loadChunk(ChunkKey chunk) const;
	void loadAllChunks() const;
	// A permanent chunk is loaded immediately and never unloaded by unloadIdleChunks.
	void setChunkPermanent(ChunkKey chunk, bool permanent);
	bool isChunkPermanent(ChunkKey chunk) const { return m_permanentChunks.contains(chunk); }
	const std::set<ChunkKey>& permanentChunks() const { return m_permanentChunks; }
	// Marks loaded chunks overlapping the rectangle as used at `now` (e.g. around players).
	void markChunksActive(int minX, int minY, int maxX, int maxY, Clock::time_point now) const;
	// Stores and frees chunks that are not permanent, hold no creatures and were not active for `idleDelay`.
	// Returns the number of unloaded chunks.
	size_t unloadIdleChunks(Clock::time_point now, Clock::duration idleDelay);

	// Calls f(tile) for every tile of the loaded chunks.
	template <class F>
	void forEachTile(F&& visit) const
	{
		for (auto& [key, chunk] : m_chunks) {
			chunk->forEachTile([&](const Tile& tile) { visit(tile); });
		}
	}
	template <class F>
	void forEachTileMutable(F&& visit)
	{
		for (auto& [key, chunk] : m_chunks) {
			chunk->forEachTile(visit);
		}
	}
	// Loaded tiles sorted by z, y, x (deterministic order for saving).
	std::vector<const Tile*> sortedTiles() const;

	// Creature spatial index (ids only; owner keeps the objects).
	void indexCreature(uint32_t creatureId, const Position& position);
	void unindexCreature(uint32_t creatureId, const Position& position);
	// Calls f(id) for creatures indexed within the inclusive rect on floors [minZ, maxZ].
	template <class F>
	void forEachCreatureIn(int minX, int minY, int maxX, int maxY, int minZ, int maxZ, F&& visit) const
	{
		minX = std::max(0, minX);
		minY = std::max(0, minY);
		for (int z = std::max(0, minZ); z <= std::min(MAX_Z, maxZ); ++z) {
			for (int cellX = minX >> CELL_BITS; cellX <= (maxX >> CELL_BITS); ++cellX) {
				for (int cellY = minY >> CELL_BITS; cellY <= (maxY >> CELL_BITS); ++cellY) {
					auto found = m_creatureCells.find(cellKey(cellX, cellY, z));
					if (found != m_creatureCells.end()) {
						for (uint32_t creatureId : found->second) {
							visit(creatureId);
						}
					}
				}
			}
		}
	}

private:
	using FloorTiles = std::array<std::unique_ptr<Tile>, CHUNK_SIZE * CHUNK_SIZE>;
	struct Chunk
	{
		std::array<std::unique_ptr<FloorTiles>, FLOOR_COUNT> floors;
		Clock::time_point lastActive = Clock::now();

		// Calls f(Tile&) for every tile; constness is applied by the Map wrappers.
		template <class F>
		void forEachTile(F&& visit) const
		{
			for (const auto& floor : floors) {
				if (!floor) {
					continue;
				}
				for (const auto& tile : *floor) {
					if (tile) {
						visit(*tile);
					}
				}
			}
		}
	};

	static uint64_t cellKey(int cellX, int cellY, int z)
	{
		return (uint64_t(z) << 32) | (uint64_t(cellX) << 16) | uint64_t(cellY);
	}
	static size_t slotOf(const Position& position)
	{
		return size_t(position.x & (CHUNK_SIZE - 1)) * CHUNK_SIZE + size_t(position.y & (CHUNK_SIZE - 1));
	}
	// Loads the chunk when the source has it; null when there is no such chunk or floor.
	std::unique_ptr<Tile>* findTileSlot(const Position& position) const;
	Chunk* findChunk(ChunkKey chunk) const; // loads from the source when needed; null when nobody has it
	bool chunkHasCreatures(ChunkKey chunk) const;

	// Chunks are a cache over the source: loading them is allowed from const accessors.
	mutable std::unordered_map<ChunkKey, std::unique_ptr<Chunk>> m_chunks;
	mutable size_t m_tileCount = 0;
	std::unique_ptr<ChunkSource> m_chunkSource;
	std::set<ChunkKey> m_permanentChunks;
	std::unordered_map<uint64_t, std::vector<uint32_t>> m_creatureCells;
};

} // namespace g2d
