#include <gtest/gtest.h>

#include <filesystem>

#include "Core/Paths.h"
#include "Map/Map.h"
#include "Map/Viewport.h"
#include "Serialization/MapIO.h"

using namespace g2d;

static ItemTypes makeTypes() {
    ItemTypes t;
    auto add = [&](uint16_t id, ItemKind k, bool blocking = false) {
        ItemType it;
        it.id = id;
        it.kind = k;
        it.blocking = blocking;
        it.name = "i" + std::to_string(id);
        t.add(it);
    };
    add(1, ItemKind::Ground);
    add(2, ItemKind::Ground);
    add(10, ItemKind::Border);
    add(20, ItemKind::Bottom, true);
    add(30, ItemKind::Common);
    add(31, ItemKind::Common);
    add(40, ItemKind::Top);
    return t;
}

TEST(Tile, StackOrderIsDeterministic) {
    auto types = makeTypes();
    Tile t({1, 1, 7});
    t.addItem(Item(40), types);
    t.addItem(Item(30), types);
    t.addItem(Item(20), types);
    t.addItem(Item(1), types);
    t.addItem(Item(31), types);
    t.addItem(Item(10), types);
    std::vector<uint16_t> ids;
    for (auto& i : t.items()) {
        ids.push_back(i.typeId);
    }
    EXPECT_EQ(ids, (std::vector<uint16_t>{1, 10, 20, 30, 31, 40}));
    t.addItem(Item(2), types);  // ground replaced
    EXPECT_EQ(t.items().front().typeId, 2);
    EXPECT_EQ(t.items().size(), 6u);
    EXPECT_TRUE(t.shiftItem(3, 1, types));  // swap the two commons
    EXPECT_EQ(t.items()[3].typeId, 31);
    EXPECT_FALSE(t.shiftItem(4, 1, types));  // cannot cross into Top layer
}

TEST(Tile, Walkability) {
    auto types = makeTypes();
    Tile t({0, 0, 7});
    EXPECT_FALSE(t.isWalkable(types));
    t.addItem(Item(1), types);
    EXPECT_TRUE(t.isFree(types));
    t.addCreature(5);
    EXPECT_FALSE(t.isFree(types));
    t.removeCreature(5);
    t.addItem(Item(20), types);
    EXPECT_FALSE(t.isWalkable(types));
}

TEST(Map, SparseLookupAndCreatureIndex) {
    Map m;
    m.width = 200;
    m.height = 200;
    m.getOrCreateTile({100, 150, 3});
    EXPECT_NE(m.getTile({100, 150, 3}), nullptr);
    EXPECT_EQ(m.getTile({100, 150, 4}), nullptr);
    EXPECT_EQ(m.tileCount(), 1u);
    m.indexCreature(7, {50, 50, 7});
    int n = 0;
    m.forEachCreatureIn(40, 40, 60, 60, 7, 7, [&](uint32_t id) {
        EXPECT_EQ(id, 7u);
        ++n;
    });
    EXPECT_EQ(n, 1);
    m.unindexCreature(7, {50, 50, 7});
    n = 0;
    m.forEachCreatureIn(0, 0, 199, 199, 0, 15, [&](uint32_t) { ++n; });
    EXPECT_EQ(n, 0);
}

TEST(Viewport, FloorsAndVisibility) {
    auto f = visibleFloors(7);
    EXPECT_EQ(f.start, 7);
    EXPECT_EQ(f.end, 0);
    f = visibleFloors(9);
    EXPECT_EQ(f.start, 7);
    EXPECT_EQ(f.end, 11);
    const Position v{20, 20, 7};
    EXPECT_TRUE(canSee(v, {12, 14, 7}));
    EXPECT_FALSE(canSee(v, {11, 14, 7}));
    EXPECT_TRUE(canSee(v, {29, 27, 7}));
    EXPECT_FALSE(canSee(v, {20, 20, 8}));  // underground hidden from surface
    EXPECT_TRUE(canSee(v, {30, 28, 6}));   // floor above is offset by +1
    EXPECT_FALSE(canSee({20, 20, 9}, {20, 20, 12}));
}

TEST(MapIO, RoundTripWithTransitions) {
    auto types = makeTypes();
    Map m;
    m.id = "t";
    m.name = "Test";
    m.width = 10;
    m.height = 10;
    m.spawn = {1, 1, 7};
    m.getOrCreateTile({1, 1, 7}).addItem(Item(1), types);
    Item stairs(30);
    stairs.actionId = 77;
    stairs.transition = Transition{TransitionType::MapChange, {3, 4, 6}, "other"};
    stairs.props.emplace_back("key", "value");
    m.getOrCreateTile({2, 1, 7}).addItem(Item(1), types);
    m.getOrCreateTile({2, 1, 7}).addItem(stairs, types);
    const auto path = std::filesystem::temp_directory_path() / "g2d_test_map.json";
    std::string err;
    ASSERT_TRUE(saveMap(path, m, err)) << err;
    Map l;
    ASSERT_TRUE(loadMap(path, l, types, err)) << err;
    EXPECT_EQ(l.id, "t");
    ASSERT_NE(l.getTile({2, 1, 7}), nullptr);
    EXPECT_TRUE(l.getTile({2, 1, 7})->sameContent(*m.getTile({2, 1, 7})));
    std::filesystem::remove(path);
}

TEST(MapIO, ShippedMapsLoad) {
    const auto root = findDataRoot();
    ItemTypes types;
    std::string err;
    ASSERT_TRUE(types.load(root / "Data" / "items.json", err)) << err;
    for (const char* f : {"Maps/town.json", "Maps/forest.json"}) {
        Map m;
        EXPECT_TRUE(loadMap(root / f, m, types, err)) << f << ": " << err;
        EXPECT_GT(m.tileCount(), 100u);
    }
}

#include "Map/Pathfinding.h"

TEST(Pathfinding, GoesAroundWallsAndReportsUnreachable) {
    // 10x10 open floor with a vertical wall at x=5 (gap at y=9)
    auto passable = [](const g2d::Position& p) { return p.x < 10 && p.y < 10 && !(p.x == 5 && p.y < 9); };
    const g2d::Position from{2, 2, 7}, target{8, 2, 7};
    auto adjacent = [&](const g2d::Position& p) { return p.isAdjacent(target) && p != target; };
    auto path = g2d::findPath(from, target, adjacent, passable);
    ASSERT_FALSE(path.empty());
    g2d::Position p = from;
    for (auto d : path) {
        p = p.moved(d);
        EXPECT_TRUE(passable(p));
    }
    EXPECT_TRUE(adjacent(p));
    EXPECT_EQ(path.size(), 18u);  // 7 down to the gap row, 5 east, 6 up to (7,3) next to the target
    // no gap: unreachable
    auto closed = [](const g2d::Position& q) { return q.x < 10 && q.y < 10 && q.x != 5; };
    EXPECT_TRUE(g2d::findPath(from, target, adjacent, closed).empty());
    // already at a goal
    EXPECT_TRUE(g2d::findPath({7, 2, 7}, target, adjacent, passable).empty());
}
