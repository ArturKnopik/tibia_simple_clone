#include "Assets/Assets.h"
#include "Core/Paths.h"
#include "Map/Map.h"
#include "Map/Viewport.h"
#include "Protocol/Protocol.h"
#include "Map/MapIO.h"

#include <algorithm>
#include <filesystem>
#include <gtest/gtest.h>

using namespace g2d;

static ItemTypes makeTypes()
{
	ItemTypes types;
	auto add = [&](uint16_t id, ItemKind kind, bool blocking = false) {
		ItemType itemType;
		itemType.id = id;
		itemType.kind = kind;
		itemType.blocking = blocking;
		itemType.name = "i" + std::to_string(id);
		types.add(itemType);
	};
	add(1, ItemKind::Ground);
	add(2, ItemKind::Ground);
	add(10, ItemKind::Border);
	add(20, ItemKind::Bottom, true);
	add(30, ItemKind::Common);
	add(31, ItemKind::Common);
	add(40, ItemKind::Top);
	ItemType coins; // stackable, default max stack
	coins.id = 50;
	coins.kind = ItemKind::Common;
	coins.stackable = true;
	coins.maxStack = DEFAULT_MAX_STACK;
	types.add(coins);
	ItemType apples = coins; // stackable with a custom max stack
	apples.id = 51;
	apples.maxStack = 20;
	types.add(apples);
	return types;
}

TEST(Tile, StackOrderIsDeterministic)
{
	auto types = makeTypes();
	Tile tile({1, 1, 7});
	tile.addItem(Item(40), types);
	tile.addItem(Item(30), types);
	tile.addItem(Item(20), types);
	tile.addItem(Item(1), types);
	tile.addItem(Item(31), types);
	tile.addItem(Item(10), types);
	std::vector<uint16_t> ids;
	for (auto& item : tile.items()) {
		ids.push_back(item.typeId);
	}
	EXPECT_EQ(ids, (std::vector<uint16_t>{1, 10, 20, 30, 31, 40}));
	tile.addItem(Item(2), types); // ground replaced
	EXPECT_EQ(tile.items().front().typeId, 2);
	EXPECT_EQ(tile.items().size(), 6u);
	EXPECT_TRUE(tile.shiftItem(3, 1, types)); // swap the two commons
	EXPECT_EQ(tile.items()[3].typeId, 31);
	EXPECT_FALSE(tile.shiftItem(4, 1, types)); // cannot cross into Top layer
}

TEST(Tile, Walkability)
{
	auto types = makeTypes();
	Tile tile({0, 0, 7});
	EXPECT_FALSE(tile.isWalkable(types));
	tile.addItem(Item(1), types);
	EXPECT_TRUE(tile.isFree(types));
	tile.addCreature(5);
	EXPECT_FALSE(tile.isFree(types));
	tile.removeCreature(5);
	tile.addItem(Item(20), types);
	EXPECT_FALSE(tile.isWalkable(types));
}

TEST(Map, SparseLookupAndCreatureIndex)
{
	Map map;
	map.getOrCreateTile({100, 150, 3});
	EXPECT_NE(map.getTile({100, 150, 3}), nullptr);
	EXPECT_EQ(map.getTile({100, 150, 4}), nullptr);
	EXPECT_EQ(map.tileCount(), 1u);
	map.indexCreature(7, {50, 50, 7});
	int visited = 0;
	map.forEachCreatureIn(40, 40, 60, 60, 7, 7, [&](uint32_t id) {
		EXPECT_EQ(id, 7u);
		++visited;
	});
	EXPECT_EQ(visited, 1);
	map.unindexCreature(7, {50, 50, 7});
	visited = 0;
	map.forEachCreatureIn(0, 0, 199, 199, 0, 15, [&](uint32_t) { ++visited; });
	EXPECT_EQ(visited, 0);
}

TEST(Viewport, FloorsAndVisibility)
{
	auto floors = visibleFloors(7);
	EXPECT_EQ(floors.start, 7);
	EXPECT_EQ(floors.end, 0);
	floors = visibleFloors(9);
	EXPECT_EQ(floors.start, 7);
	EXPECT_EQ(floors.end, 11);
	const Position viewer{20, 20, 7};
	EXPECT_TRUE(canSee(viewer, {12, 14, 7}));
	EXPECT_FALSE(canSee(viewer, {11, 14, 7}));
	EXPECT_TRUE(canSee(viewer, {29, 27, 7}));
	EXPECT_FALSE(canSee(viewer, {20, 20, 8})); // underground hidden from surface
	EXPECT_TRUE(canSee(viewer, {30, 28, 6}));  // floor above is offset by +1
	EXPECT_FALSE(canSee({20, 20, 9}, {20, 20, 12}));
}

TEST(MapIO, RoundTripWithTransitions)
{
	auto types = makeTypes();
	Map map;
	map.id = "t";
	map.name = "Test";
	map.spawn = {1, 1, 7};
	map.getOrCreateTile({1, 1, 7}).addItem(Item(1), types);
	Item stairs(30);
	stairs.actionId = 77;
	stairs.transition = Transition{TransitionType::Teleport, {3, 4, 6}};
	stairs.properties.emplace_back("key", "value");
	map.getOrCreateTile({2, 1, 7}).addItem(Item(1), types);
	map.getOrCreateTile({2, 1, 7}).addItem(stairs, types);
	const auto path = std::filesystem::temp_directory_path() / "g2d_test_map.json";
	std::string error;
	ASSERT_TRUE(saveMap(path, map, error)) << error;
	Map loaded;
	ASSERT_TRUE(loadMap(path, loaded, types, error)) << error;
	EXPECT_EQ(loaded.id, "t");
	ASSERT_NE(loaded.getTile({2, 1, 7}), nullptr);
	EXPECT_TRUE(loaded.getTile({2, 1, 7})->sameContent(*map.getTile({2, 1, 7})));
	std::filesystem::remove(path);
}

TEST(MapIO, ShippedMapsLoad)
{
	const auto root = findDataRoot();
	Assets assets;
	const ItemTypes& types = assets.items;
	std::string error;
	ASSERT_TRUE(assets.load(root / "Data" / "assets.json", error)) << error;
	for (const char* file : {"Maps/world.json"}) {
		Map map;
		EXPECT_TRUE(loadMap(root / file, map, types, error)) << file << ": " << error;
		const size_t eagerTiles = map.tileCount(); // only permanent chunks are loaded up front
		map.loadAllChunks();
		EXPECT_LT(eagerTiles, map.tileCount());
		EXPECT_GT(map.tileCount(), 100u);
	}
}

#include "Map/Pathfinding.h"

TEST(Pathfinding, GoesAroundWallsAndReportsUnreachable)
{
	// 10x10 open floor with a vertical wall at x=5 (gap at y=9)
	auto passable = [](const g2d::Position& position) {
		return position.x < 10 && position.y < 10 && !(position.x == 5 && position.y < 9);
	};
	const g2d::Position from{2, 2, 7}, target{8, 2, 7};
	auto adjacent = [&](const g2d::Position& position) { return position.isAdjacent(target) && position != target; };
	auto path = g2d::findPath(from, target, adjacent, passable);
	ASSERT_FALSE(path.empty());
	g2d::Position walker = from;
	for (auto direction : path) {
		walker = walker.moved(direction);
		EXPECT_TRUE(passable(walker));
	}
	EXPECT_TRUE(adjacent(walker));
	EXPECT_EQ(path.size(), 18u); // 7 down to the gap row, 5 east, 6 up to (7,3) next to the target
	// no gap: unreachable
	auto closed = [](const g2d::Position& position) { return position.x < 10 && position.y < 10 && position.x != 5; };
	EXPECT_TRUE(g2d::findPath(from, target, adjacent, closed).empty());
	// already at a goal
	EXPECT_TRUE(g2d::findPath({7, 2, 7}, target, adjacent, passable).empty());
}

// ------------------------------------------------------------------ chunks

namespace {
// Saves a map with tiles in chunk (0,0) and chunk (3,0), then loads it back lazily.
void makeChunkedMap(const ItemTypes& types, Map& loaded, bool permanentFirstChunk)
{
	Map source;
	source.id = "chunks";
	source.spawn = {1, 1, 7};
	source.getOrCreateTile({1, 1, 7}).addItem(Item(1), types);
	source.getOrCreateTile({100, 5, 7}).addItem(Item(1), types);
	if (permanentFirstChunk) {
		source.setChunkPermanent(Map::chunkKey(0, 0), true);
	}
	const auto path = std::filesystem::temp_directory_path() / "g2d_test_chunks.json";
	std::string error;
	ASSERT_TRUE(saveMap(path, source, error)) << error;
	ASSERT_TRUE(loadMap(path, loaded, types, error)) << error;
	std::filesystem::remove(path);
}
} // namespace

TEST(MapChunks, LoadOnDemandAndUnloadWhenIdle)
{
	auto types = makeTypes();
	Map map;
	makeChunkedMap(types, map, false);
	const auto farChunk = Map::chunkKeyOf({100, 5, 7});
	EXPECT_EQ(map.loadedChunkCount(), 0u);
	ASSERT_NE(map.getTile({100, 5, 7}), nullptr); // loads chunk (3,0) on access
	EXPECT_TRUE(map.isChunkLoaded(farChunk));
	EXPECT_EQ(map.getTile({200, 200, 7}), nullptr); // unknown chunks are not created by reads
	EXPECT_FALSE(map.isChunkLoaded(Map::chunkKeyOf({200, 200, 7})));

	// modify, then let the chunk go idle: the change survives the unload
	map.getTile({100, 5, 7})->addItem(Item(30), types);
	const auto start = Map::Clock::now();
	map.markChunksActive(100, 5, 100, 5, start);
	EXPECT_EQ(map.unloadIdleChunks(start + std::chrono::seconds(5), std::chrono::seconds(10)), 0u);
	EXPECT_EQ(map.unloadIdleChunks(start + std::chrono::seconds(10), std::chrono::seconds(10)), 1u);
	EXPECT_FALSE(map.isChunkLoaded(farChunk));
	EXPECT_EQ(map.tileCount(), 0u);
	const Tile* reloaded = map.getTile({100, 5, 7});
	ASSERT_NE(reloaded, nullptr);
	EXPECT_EQ(reloaded->items().size(), 2u);
}

TEST(MapChunks, PermanentAndOccupiedChunksStayLoaded)
{
	auto types = makeTypes();
	Map map;
	makeChunkedMap(types, map, true);
	EXPECT_TRUE(map.isChunkLoaded(Map::chunkKey(0, 0))); // permanent chunks load immediately
	map.loadAllChunks();
	map.indexCreature(7, {100, 5, 7}); // a creature keeps its chunk alive
	const auto later = Map::Clock::now() + std::chrono::hours(1);
	EXPECT_EQ(map.unloadIdleChunks(later, std::chrono::seconds(1)), 0u);
	map.unindexCreature(7, {100, 5, 7});
	EXPECT_EQ(map.unloadIdleChunks(later, std::chrono::seconds(1)), 1u);
	EXPECT_TRUE(map.isChunkLoaded(Map::chunkKey(0, 0)));
	map.setChunkPermanent(Map::chunkKey(0, 0), false);
	EXPECT_EQ(map.unloadIdleChunks(later, std::chrono::seconds(1)), 1u);
	EXPECT_EQ(map.loadedChunkCount(), 0u);
}

TEST(MapChunks, WorldIsUnboundedAndPermanentFlagIsSaved)
{
	auto types = makeTypes();
	Map map;
	map.id = "big";
	map.getOrCreateTile({60000, 61000, 7}).addItem(Item(1), types);
	map.setChunkPermanent(Map::chunkKeyOf({60000, 61000, 7}), true);
	const auto path = std::filesystem::temp_directory_path() / "g2d_test_big.json";
	std::string error;
	ASSERT_TRUE(saveMap(path, map, error)) << error;
	Map loaded;
	ASSERT_TRUE(loadMap(path, loaded, types, error)) << error;
	std::filesystem::remove(path);
	EXPECT_TRUE(loaded.isChunkPermanent(Map::chunkKeyOf({60000, 61000, 7})));
	ASSERT_NE(loaded.getTile({60000, 61000, 7}), nullptr);
	EXPECT_FALSE(Map::isValidPosition({1, 1, MAX_Z + 1}));
}

// ------------------------------------------------------------------ stacks

TEST(TileStacks, StackableItemsMergeUpToMaxAndOverflowIntoNewStacks)
{
	auto types = makeTypes();
	Tile tile({1, 1, 7});
	tile.addItem(Item(1), types);
	ASSERT_TRUE(tile.addItemStacked(Item(50, 60), types, MAX_ITEMS_PER_TILE));
	ASSERT_TRUE(tile.addItemStacked(Item(50, 70), types, MAX_ITEMS_PER_TILE)); // 60 + 40 -> 100, rest 30 new stack
	ASSERT_EQ(tile.items().size(), 3u);
	EXPECT_EQ(tile.items()[1].count, 100);
	EXPECT_EQ(tile.items()[2].count, 30);
	ASSERT_TRUE(tile.addItemStacked(Item(51, 45), types, MAX_ITEMS_PER_TILE)); // apples: 20 + 20 + 5
	EXPECT_EQ(tile.items().size(), 6u);
	EXPECT_EQ(tile.removeItemsOfType(50, 50), 50); // the top-most coin stack (30) goes first, then 20 of the 100
	EXPECT_EQ(
	    std::count_if(tile.items().begin(), tile.items().end(), [](const Item& item) { return item.typeId == 50; }), 1);
}

TEST(TileStacks, SeveralIdenticalNonStackableItemsShareATile)
{
	auto types = makeTypes();
	Tile tile({1, 1, 7});
	for (int i = 0; i < 3; ++i) {
		ASSERT_TRUE(tile.addItemStacked(Item(30), types, MAX_ITEMS_PER_TILE));
	}
	EXPECT_EQ(tile.items().size(), 3u);
	EXPECT_EQ(tile.removeItemCount(1, 5), 1);
	EXPECT_EQ(tile.items().size(), 2u);
}

TEST(TileStacks, ItemsWithScriptsDoNotMergeAndCapacityIsChecked)
{
	auto types = makeTypes();
	Tile tile({1, 1, 7});
	Item scripted(50, 10);
	scripted.actionId = 5;
	ASSERT_TRUE(tile.addItemStacked(scripted, types, MAX_ITEMS_PER_TILE));
	ASSERT_TRUE(tile.addItemStacked(Item(50, 10), types, MAX_ITEMS_PER_TILE));
	EXPECT_EQ(tile.items().size(), 2u);
	EXPECT_FALSE(tile.addItemStacked(Item(51, 41), types, 4)); // needs 3 new stacks, only 2 free
	EXPECT_EQ(tile.items().size(), 2u);                        // nothing changed
	EXPECT_EQ(tile.newStacksNeeded(Item(50, 95), types), 1u);  // 90 fit onto the plain stack
}

TEST(TileStacks, MaxStackComesFromTheItemDefinitions)
{
	const auto root = findDataRoot();
	Assets assets;
	const ItemTypes& types = assets.items;
	std::string error;
	ASSERT_TRUE(assets.load(root / "Data" / "assets.json", error)) << error;
	EXPECT_EQ(assets.settings.defaultMaxStack, DEFAULT_MAX_STACK);
	EXPECT_EQ(types.maxStackOf(64), 100); // gold coin: default
	EXPECT_EQ(types.maxStackOf(65), 20);  // apple: own maxStack
	EXPECT_EQ(types.maxStackOf(67), 1);   // sword: not stackable
}
