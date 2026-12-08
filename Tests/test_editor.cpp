#include <gtest/gtest.h>

#include <boost/asio.hpp>

#include "Core/Paths.h"
#include "EditorDocument.h"
#include "Game.h"
#include "Serialization/MapIO.h"

using namespace g2d;

namespace {

ItemTypes loadTypes() {
    ItemTypes t;
    std::string err;
    EXPECT_TRUE(t.load(findDataRoot() / "Data" / "items.json", err)) << err;
    return t;
}

std::vector<uint16_t> ids(const Map& m, Position p) {
    std::vector<uint16_t> v;
    if (const Tile* t = m.getTile(p)) {
        for (auto& i : t->items()) {
            v.push_back(i.typeId);
        }
    }
    return v;
}

}  // namespace

TEST(Editor, PaintUndoRedoAsOneStroke) {
    auto types = loadTypes();
    EditorDocument doc(types);
    doc.newMap("m", "M", 20, 20, 1);
    doc.begin("paint");
    for (uint16_t x = 2; x < 6; ++x) {
        doc.placeItem({x, 3, 7}, Item(22));  // trees
    }
    doc.placeItem({2, 3, 7}, Item(22));  // duplicate ignored
    doc.end();
    EXPECT_EQ(ids(doc.map, {2, 3, 7}), (std::vector<uint16_t>{1, 22}));
    ASSERT_TRUE(doc.undo());
    for (uint16_t x = 2; x < 6; ++x) {
        EXPECT_EQ(ids(doc.map, {x, 3, 7}), (std::vector<uint16_t>{1}));
    }
    ASSERT_TRUE(doc.redo());
    EXPECT_EQ(ids(doc.map, {5, 3, 7}), (std::vector<uint16_t>{1, 22}));
    EXPECT_FALSE(doc.redo());
}

TEST(Editor, StackEditingKeepsLayerOrder) {
    auto types = loadTypes();
    EditorDocument doc(types);
    doc.newMap("m", "M", 10, 10, 0);
    const Position p{1, 1, 7};
    doc.placeItem(p, Item(80));  // top
    doc.placeItem(p, Item(60));  // common
    doc.placeItem(p, Item(1));   // ground
    doc.placeItem(p, Item(62));  // common
    EXPECT_EQ(ids(doc.map, p), (std::vector<uint16_t>{1, 60, 62, 80}));
    EXPECT_TRUE(doc.shiftItem(p, 1, 1));
    EXPECT_EQ(ids(doc.map, p), (std::vector<uint16_t>{1, 62, 60, 80}));
    EXPECT_FALSE(doc.shiftItem(p, 2, 1));  // cannot move a common item above the top layer
    doc.placeItem(p, Item(4));             // ground replaced
    EXPECT_EQ(ids(doc.map, p).front(), 4);
    EXPECT_TRUE(doc.removeItemAt(p, 3));
    doc.undo();
    EXPECT_EQ(ids(doc.map, p), (std::vector<uint16_t>{4, 62, 60, 80}));
}

TEST(Editor, CopyPasteAndResize) {
    auto types = loadTypes();
    EditorDocument doc(types);
    doc.newMap("m", "M", 30, 30, 1);
    doc.placeItem({2, 2, 7}, Item(20));
    doc.placeItem({3, 3, 7}, Item(61));
    doc.copy(2, 2, 3, 3, 7);
    doc.paste({10, 10, 7});
    EXPECT_EQ(ids(doc.map, {10, 10, 7}), (std::vector<uint16_t>{1, 20}));
    EXPECT_EQ(ids(doc.map, {11, 11, 7}), (std::vector<uint16_t>{1, 61}));
    doc.undo();
    EXPECT_EQ(ids(doc.map, {10, 10, 7}), (std::vector<uint16_t>{1}));
    doc.resize(12, 12);
    EXPECT_EQ(doc.map.getTile({20, 20, 7}), nullptr);
    doc.undo();
    EXPECT_EQ(doc.map.width, 30);
    EXPECT_NE(doc.map.getTile({20, 20, 7}), nullptr);
}

TEST(Editor, ValidateFindsBrokenTransitions) {
    auto types = loadTypes();
    EditorDocument doc(types);
    doc.newMap("m", "M", 10, 10, 1);
    Item tp(29);
    tp.transition = Transition{TransitionType::Teleport, {9, 9, 6}, ""};  // floor 6 has no tiles
    doc.placeItem({1, 1, 7}, tp);
    auto problems = doc.validate();
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_NE(problems[0].find("not walkable"), std::string::npos);
    tp.transition->dest = {5, 5, 7};
    ASSERT_TRUE(doc.replaceItem({1, 1, 7}, 1, tp));
    EXPECT_TRUE(doc.validate().empty());
}

TEST(Editor, SavedMapMatchesOriginalAndLoadsInServer) {
    auto types = loadTypes();
    const auto root = findDataRoot();
    EditorDocument doc(types);
    std::string err;
    ASSERT_TRUE(doc.load(root / "Maps" / "town.json", err)) << err;
    EXPECT_TRUE(doc.validate().empty());
    const auto tmp = std::filesystem::temp_directory_path() / "g2d_editor_town.json";
    ASSERT_TRUE(doc.save(tmp, err)) << err;
    Map original, resaved;
    ASSERT_TRUE(loadMap(root / "Maps" / "town.json", original, types, err));
    ASSERT_TRUE(loadMap(tmp, resaved, types, err)) << err;
    EXPECT_EQ(original.tileCount(), resaved.tileCount());
    original.forEachTile([&](const Tile& t) {
        const Tile* r = resaved.getTile(t.position());
        ASSERT_NE(r, nullptr);
        EXPECT_TRUE(t.sameContent(*r)) << t.position().str();
    });

    // a brand-new editor map with a portal back to town is accepted by the server
    EditorDocument fresh(types);
    fresh.newMap("arena", "Arena", 16, 16, 6);
    Item portal(30);
    portal.transition = Transition{TransitionType::MapChange, {12, 12, 7}, "town"};
    fresh.placeItem({8, 8, 7}, portal);
    const auto arena = std::filesystem::temp_directory_path() / "g2d_editor_arena.json";
    ASSERT_TRUE(fresh.save(arena, err)) << err;

    boost::asio::io_context io;
    ServerConfig cfg;
    cfg.root = root;
    cfg.maps = {tmp.string(), "Maps/forest.json", arena.string()};
    cfg.playersDir = (std::filesystem::temp_directory_path() / "g2d_editor_players").string();
    Game game(io, cfg);
    ASSERT_TRUE(game.init(err)) << err;
    ASSERT_NE(game.getMap("arena"), nullptr);
    const Tile* t = game.getMap("arena")->getTile({8, 8, 7});
    ASSERT_NE(t, nullptr);
    ASSERT_NE(t->transitionItem(), nullptr);
    EXPECT_EQ(t->transitionItem()->transition->destMap, "town");
    std::filesystem::remove(tmp);
    std::filesystem::remove(arena);
}
