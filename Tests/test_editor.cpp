#include "Core/Paths.h"
#include "EditorDocument.h"
#include "Game.h"
#include "Serialization/MapIO.h"

#include <boost/asio.hpp>
#include <gtest/gtest.h>

using namespace g2d;

namespace {

ItemTypes loadTypes()
{
	ItemTypes types;
	std::string error;
	EXPECT_TRUE(types.load(findDataRoot() / "Data" / "items.json", error)) << error;
	return types;
}

std::vector<uint16_t> ids(const Map& map, Position position)
{
	std::vector<uint16_t> result;
	if (const Tile* tile = map.getTile(position)) {
		for (auto& item : tile->items()) {
			result.push_back(item.typeId);
		}
	}
	return result;
}

} // namespace

TEST(Editor, PaintUndoRedoAsOneStroke)
{
	auto types = loadTypes();
	EditorDocument document(types);
	document.newMap("m", "M", 20, 20, 1);
	document.begin("paint");
	for (uint16_t x = 2; x < 6; ++x) {
		document.placeItem({x, 3, 7}, Item(22)); // trees
	}
	document.placeItem({2, 3, 7}, Item(22)); // duplicate ignored
	document.end();
	EXPECT_EQ(ids(document.map, {2, 3, 7}), (std::vector<uint16_t>{1, 22}));
	ASSERT_TRUE(document.undo());
	for (uint16_t x = 2; x < 6; ++x) {
		EXPECT_EQ(ids(document.map, {x, 3, 7}), (std::vector<uint16_t>{1}));
	}
	ASSERT_TRUE(document.redo());
	EXPECT_EQ(ids(document.map, {5, 3, 7}), (std::vector<uint16_t>{1, 22}));
	EXPECT_FALSE(document.redo());
}

TEST(Editor, StackEditingKeepsLayerOrder)
{
	auto types = loadTypes();
	EditorDocument document(types);
	document.newMap("m", "M", 10, 10, 0);
	const Position position{1, 1, 7};
	document.placeItem(position, Item(80)); // top
	document.placeItem(position, Item(60)); // common
	document.placeItem(position, Item(1));  // ground
	document.placeItem(position, Item(62)); // common
	EXPECT_EQ(ids(document.map, position), (std::vector<uint16_t>{1, 60, 62, 80}));
	EXPECT_TRUE(document.shiftItem(position, 1, 1));
	EXPECT_EQ(ids(document.map, position), (std::vector<uint16_t>{1, 62, 60, 80}));
	EXPECT_FALSE(document.shiftItem(position, 2, 1)); // cannot move a common item above the top layer
	document.placeItem(position, Item(4));            // ground replaced
	EXPECT_EQ(ids(document.map, position).front(), 4);
	EXPECT_TRUE(document.removeItemAt(position, 3));
	document.undo();
	EXPECT_EQ(ids(document.map, position), (std::vector<uint16_t>{4, 62, 60, 80}));
}

TEST(Editor, CopyPasteAndResize)
{
	auto types = loadTypes();
	EditorDocument document(types);
	document.newMap("m", "M", 30, 30, 1);
	document.placeItem({2, 2, 7}, Item(20));
	document.placeItem({3, 3, 7}, Item(61));
	document.copy(2, 2, 3, 3, 7);
	document.paste({10, 10, 7});
	EXPECT_EQ(ids(document.map, {10, 10, 7}), (std::vector<uint16_t>{1, 20}));
	EXPECT_EQ(ids(document.map, {11, 11, 7}), (std::vector<uint16_t>{1, 61}));
	document.undo();
	EXPECT_EQ(ids(document.map, {10, 10, 7}), (std::vector<uint16_t>{1}));
}

TEST(Editor, ValidateFindsBrokenTransitions)
{
	auto types = loadTypes();
	EditorDocument document(types);
	document.newMap("m", "M", 10, 10, 1);
	Item teleport(29);
	teleport.transition = Transition{TransitionType::Teleport, {9, 9, 6}}; // floor 6 has no tiles
	document.placeItem({1, 1, 7}, teleport);
	auto problems = document.validate();
	ASSERT_EQ(problems.size(), 1u);
	EXPECT_NE(problems[0].find("not walkable"), std::string::npos);
	teleport.transition->destination = {5, 5, 7};
	ASSERT_TRUE(document.replaceItem({1, 1, 7}, 1, teleport));
	EXPECT_TRUE(document.validate().empty());
}

TEST(Editor, SavedMapMatchesOriginalAndLoadsInServer)
{
	auto types = loadTypes();
	const auto root = findDataRoot();
	EditorDocument document(types);
	std::string error;
	ASSERT_TRUE(document.load(root / "Maps" / "world.json", error)) << error;
	EXPECT_TRUE(document.validate().empty());
	const auto temporaryFile = std::filesystem::temp_directory_path() / "g2d_editor_world.json";
	ASSERT_TRUE(document.save(temporaryFile, error)) << error;
	Map original, resaved;
	ASSERT_TRUE(loadMap(root / "Maps" / "world.json", original, types, error));
	ASSERT_TRUE(loadMap(temporaryFile, resaved, types, error)) << error;
	original.loadAllChunks();
	resaved.loadAllChunks();
	EXPECT_EQ(original.tileCount(), resaved.tileCount());
	original.forEachTile([&](const Tile& originalTile) {
		const Tile* resavedTile = resaved.getTile(originalTile.position());
		ASSERT_NE(resavedTile, nullptr);
		EXPECT_TRUE(originalTile.sameContent(*resavedTile)) << originalTile.position().str();
	});

	// the re-saved world runs in the server
	{
		boost::asio::io_context io;
		ServerConfig config;
		config.root = root;
		config.map = temporaryFile.string();
		config.playersDirectory = (std::filesystem::temp_directory_path() / "g2d_editor_players").string();
		Game game(io, config);
		ASSERT_TRUE(game.init(error)) << error;
		EXPECT_EQ(game.map().tileCount(), original.tileCount());
	}

	// a brand-new editor map with a teleport is accepted by the server as its world
	EditorDocument fresh(types);
	fresh.newMap("arena", "Arena", 16, 16, 6);
	Item portal(29);
	portal.transition = Transition{TransitionType::Teleport, {4, 4, 7}};
	fresh.placeItem({8, 8, 7}, portal);
	const auto arena = std::filesystem::temp_directory_path() / "g2d_editor_arena.json";
	ASSERT_TRUE(fresh.save(arena, error)) << error;

	boost::asio::io_context io;
	ServerConfig config;
	config.root = root;
	config.map = arena.string();
	config.playersDirectory = (std::filesystem::temp_directory_path() / "g2d_editor_players").string();
	Game game(io, config);
	ASSERT_TRUE(game.init(error)) << error;
	EXPECT_EQ(game.map().id, "arena");
	const Tile* tile = game.map().getTile({8, 8, 7});
	ASSERT_NE(tile, nullptr);
	ASSERT_NE(tile->transitionItem(), nullptr);
	EXPECT_EQ(tile->transitionItem()->transition->destination, (Position{4, 4, 7}));
	std::filesystem::remove(temporaryFile);
	std::filesystem::remove(arena);
}
