#include "Assets/Assets.h"
#include "Core/Paths.h"
#include "EditorDocument.h"
#include "Game.h"
#include "ScriptEngine.h"
#include "Map/MapIO.h"
#include "SpawnFile.h"

#include <boost/asio.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

using namespace g2d;

namespace {

ItemTypes loadTypes()
{
	Assets assets;
	std::string error;
	EXPECT_TRUE(assets.load(findDataRoot() / "Data" / "assets.json", error)) << error;
	return assets.items;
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

// A ladder leads one floor up, south of its own spot; its stored destination is ignored.
TEST(Editor, LadderTargetFollowsItsPosition)
{
	const Transition ladder{TransitionType::Ladder, {1, 1, 1}};
	EXPECT_EQ(transitionTarget(ladder, {15, 21, 8}), (Position{15, 22, 7}));
	EXPECT_FALSE(transitionTarget(ladder, {15, 21, 0}).has_value()); // nothing above the top floor
	const Transition teleport{TransitionType::Teleport, {3, 4, 7}};
	EXPECT_EQ(transitionTarget(teleport, {15, 21, 8}), (Position{3, 4, 7}));

	auto types = loadTypes();
	EditorDocument document(types);
	document.newMap("m", "M", 10, 10, 1); // floor 7 only
	Item ladderItem(27);
	ladderItem.transition = Transition{TransitionType::Ladder, {5, 5, 7}}; // walkable, but not where it leads
	document.placeItem({1, 1, 7}, ladderItem);
	const auto problems = document.validate();
	ASSERT_EQ(problems.size(), 1u);
	EXPECT_NE(problems[0].find("1,2,6"), std::string::npos) << problems[0];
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

// ------------------------------------------------------------------ monster spawns (Lua/world/spawns.lua)

namespace {

const char* const kSampleSpawns =
    "-- Monster spawns.\n"
    "-- Second header line.\n"
    "\n"
    "Spawn{center = {x = 27, y = 30, z = 7}, radius = 3, respawn = 20, monsters = {\n"
    "    {name = \"Rat\", count = 3},\n"
    "}}\n"
    "\n"
    "-- a goblin camp\n"
    "-- guarded by a wolf\n"
    "Spawn{center = {x = 70, y = 24, z = 7}, radius = 3, respawn = 45, monsters = {\n"
    "    {name = \"Goblin\", count = 3},\n"
    "    {name = \"Wolf\", count = 1},\n"
    "}}\n";

std::vector<Spawn> serverSpawns(const std::filesystem::path& spawnsFile)
{
	const auto root = findDataRoot();
	const auto luaCopy = std::filesystem::temp_directory_path() / "g2d_editor_lua";
	std::filesystem::remove_all(luaCopy);
	std::filesystem::copy(root / "Lua", luaCopy, std::filesystem::copy_options::recursive);
	std::filesystem::copy_file(spawnsFile, luaCopy / "world" / "spawns.lua",
	                           std::filesystem::copy_options::overwrite_existing);
	boost::asio::io_context io;
	ServerConfig config;
	config.root = root;
	config.luaDirectory = luaCopy.string();
	config.spawnMonsters = false;
	config.playersDirectory = (std::filesystem::temp_directory_path() / "g2d_editor_players").string();
	Game game(io, config);
	std::string error;
	EXPECT_TRUE(game.init(error)) << error;
	EXPECT_EQ(game.scripts().errorCount(), 0u);
	std::vector<Spawn> spawns = game.spawns();
	std::filesystem::remove_all(luaCopy);
	return spawns;
}

void expectSameSpawns(const std::vector<Spawn>& serverList, const std::vector<MonsterSpawn>& editorList)
{
	ASSERT_EQ(serverList.size(), editorList.size());
	for (size_t i = 0; i < serverList.size(); ++i) {
		EXPECT_EQ(serverList[i].center, editorList[i].center) << i;
		EXPECT_EQ(serverList[i].radius, editorList[i].radius) << i;
		EXPECT_EQ(serverList[i].respawnSeconds, editorList[i].respawnSeconds) << i;
		ASSERT_EQ(serverList[i].monsters.size(), editorList[i].monsters.size()) << i;
		for (size_t j = 0; j < serverList[i].monsters.size(); ++j) {
			EXPECT_EQ(serverList[i].monsters[j].monster, editorList[i].monsters[j].name);
			EXPECT_EQ(serverList[i].monsters[j].count, editorList[i].monsters[j].count);
		}
	}
}

} // namespace

TEST(EditorSpawns, ParsesSpawnsWithCommentsAndHeader)
{
	SpawnFile file;
	std::string error;
	ASSERT_TRUE(file.parse(kSampleSpawns, error)) << error;
	ASSERT_EQ(file.spawns.size(), 2u);
	EXPECT_EQ(file.header, "-- Monster spawns.\n-- Second header line.\n");
	EXPECT_EQ(file.spawns[0].center, (Position{27, 30, 7}));
	EXPECT_EQ(file.spawns[0].respawnSeconds, 20);
	EXPECT_TRUE(file.spawns[0].comment.empty());
	EXPECT_EQ(file.spawns[1].comment, (std::vector<std::string>{"-- a goblin camp", "-- guarded by a wolf"}));
	EXPECT_EQ(file.spawns[1].monsters, (std::vector<MonsterSpawn::Monster>{{"Goblin", 3}, {"Wolf", 1}}));
	// the canonical format is written back unchanged
	EXPECT_EQ(file.serialize(), kSampleSpawns);
	EXPECT_FALSE(file.dirty);
}

TEST(EditorSpawns, ReadsLikeTheServer)
{
	SpawnFile file;
	std::string error;
	// any Lua the server would run: other formatting, defaults, computed values, the server's limits
	ASSERT_TRUE(
	    file.parse("local base = 10\n"
	               "for i = 1, 2 do Spawn{center = {x = base + i, y = 5, z = 7}, monsters = {{name = 'Rat'}}} end\n"
	               "Spawn{center = {x = 1, y = 1, z = 7}, radius = 99, respawn = 0, monsters = {\n"
	               "  {name = \"Wolf\", count = 500}, -- too many\n"
	               "}}\n",
	               error))
	    << error;
	ASSERT_EQ(file.spawns.size(), 3u);
	EXPECT_EQ(file.spawns[1].center, (Position{12, 5, 7}));
	EXPECT_EQ(file.spawns[0].radius, 3);
	EXPECT_EQ(file.spawns[0].respawnSeconds, 30);
	EXPECT_EQ(file.spawns[0].monsters[0].count, 1);
	EXPECT_EQ(file.spawns[2].radius, SpawnFile::MAX_RADIUS);
	EXPECT_EQ(file.spawns[2].respawnSeconds, SpawnFile::MIN_RESPAWN_SECONDS);
	EXPECT_EQ(file.spawns[2].monsters[0].count, SpawnFile::MAX_MONSTER_COUNT);

	EXPECT_FALSE(file.parse("Spawn{center = {x = 1, y = 1}, monsters = {}}", error));
	EXPECT_FALSE(file.parse("Spawn{center = {x = 1, y = 1, z = 7}, monsters = {{count = 2}}}", error));
	EXPECT_FALSE(file.parse("Spawn{", error));
}

TEST(EditorSpawns, EditingAndSaving)
{
	SpawnFile file;
	std::string error;
	ASSERT_TRUE(file.parse(kSampleSpawns, error)) << error;
	file.monsterNames = {"Goblin", "Rat", "Skeleton", "Wolf"};

	// a new spawn with two monster types
	const size_t added = file.addSpawn({40, 41, 8}, 2, 60);
	EXPECT_TRUE(file.dirty);
	EXPECT_TRUE(file.addMonster(added, "Skeleton", 2));
	EXPECT_TRUE(file.addMonster(added, "Rat", 4));
	EXPECT_FALSE(file.addMonster(added, "Rat", 1)); // already there: change its count instead
	EXPECT_TRUE(file.setMonsterCount(added, 1, 70));
	EXPECT_EQ(file.spawns[added].monsters[1].count, SpawnFile::MAX_MONSTER_COUNT);
	EXPECT_TRUE(file.setComment(added, "crypt below the chapel\n\n-- keep it small"));
	EXPECT_EQ(file.spawns[added].comment, (std::vector<std::string>{"-- crypt below the chapel", "-- keep it small"}));

	// the goblin camp loses its wolf and moves
	EXPECT_TRUE(file.removeMonster(1, 1));
	EXPECT_TRUE(file.setCenter(1, {71, 25, 7}));
	EXPECT_TRUE(file.setRadius(1, 4));
	EXPECT_TRUE(file.setRespawn(1, 50));
	// the rat spawn goes
	EXPECT_TRUE(file.removeSpawn(0));
	EXPECT_FALSE(file.removeSpawn(5));

	// picking on the map: nearest centre wins, other floors do not count
	EXPECT_EQ(file.spawnAt({74, 28, 7}), std::optional<size_t>(0));
	EXPECT_EQ(file.spawnAt({40, 43, 8}), std::optional<size_t>(1));
	EXPECT_EQ(file.spawnAt({40, 43, 7}), std::nullopt);
	EXPECT_EQ(file.spawnAt({40, 44, 8}), std::nullopt);

	const auto saved = std::filesystem::temp_directory_path() / "g2d_editor_spawns.lua";
	ASSERT_TRUE(file.save(saved, error)) << error;
	EXPECT_FALSE(file.dirty);
	SpawnFile reloaded;
	ASSERT_TRUE(reloaded.load(saved, error)) << error;
	EXPECT_EQ(reloaded.spawns, file.spawns);
	EXPECT_EQ(reloaded.header, file.header);
	ASSERT_EQ(reloaded.spawns.size(), 2u);
	EXPECT_EQ(reloaded.spawns[0].comment, (std::vector<std::string>{"-- a goblin camp", "-- guarded by a wolf"}));
	EXPECT_EQ(reloaded.spawns[0].monsters, (std::vector<MonsterSpawn::Monster>{{"Goblin", 3}}));
	EXPECT_EQ(reloaded.spawns[1].monsters,
	          (std::vector<MonsterSpawn::Monster>{{"Skeleton", 2}, {"Rat", SpawnFile::MAX_MONSTER_COUNT}}));
	std::filesystem::remove(saved);
}

TEST(EditorSpawns, SaveRefusesWhatTheServerWouldReject)
{
	const auto saved = std::filesystem::temp_directory_path() / "g2d_editor_spawns_refused.lua";
	{
		std::ofstream stream(saved, std::ios::binary);
		stream << "-- untouched\n";
	}
	auto fileContent = [&] {
		std::ifstream stream(saved, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(stream), {});
	};
	SpawnFile file;
	std::string error;
	ASSERT_TRUE(file.parse(kSampleSpawns, error)) << error;
	file.monsterNames = {"Goblin", "Rat", "Wolf"};

	const size_t empty = file.addSpawn({5, 5, 7});
	EXPECT_FALSE(file.save(saved, error));
	EXPECT_NE(error.find("no monsters"), std::string::npos) << error;
	file.addMonster(empty, "Dragon", 1);
	EXPECT_FALSE(file.save(saved, error));
	EXPECT_NE(error.find("Dragon"), std::string::npos) << error;
	EXPECT_EQ(fileContent(), "-- untouched\n");

	// a header the editor cannot keep (a loop around the spawns) is never written
	SpawnFile looped;
	ASSERT_TRUE(
	    looped.parse("for i = 1, 2 do\n"
	                 "Spawn{center = {x = i, y = 1, z = 7}, monsters = {{name = \"Rat\"}}}\n"
	                 "end\n",
	                 error))
	    << error;
	looped.setRadius(0, 2);
	EXPECT_FALSE(looped.save(saved, error));
	EXPECT_EQ(fileContent(), "-- untouched\n");
	std::filesystem::remove(saved);
}

TEST(EditorSpawns, MonsterNamesComeFromTheMonsterScripts)
{
	const auto names = findMonsterNames(findDataRoot() / "Lua" / "monsters");
	for (const char* name : {"Rat", "Wolf", "Goblin", "Cave Spider", "Skeleton", "Stray Dog"}) {
		EXPECT_NE(std::find(names.begin(), names.end(), name), names.end()) << name;
	}
	EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
}

TEST(EditorSpawns, ServerLoadsTheSavedFile)
{
	const auto root = findDataRoot();
	const auto original = root / "Lua" / "world" / "spawns.lua";
	SpawnFile file;
	std::string error;
	ASSERT_TRUE(file.load(original, error)) << error;
	file.monsterNames = findMonsterNames(root / "Lua" / "monsters");
	ASSERT_FALSE(file.spawns.empty());
	EXPECT_TRUE(file.validate().empty());

	// saved without changes: the server registers the same spawns as from the original file
	const std::vector<Spawn> fromOriginal = serverSpawns(original);
	expectSameSpawns(fromOriginal, file.spawns);
	const auto saved = std::filesystem::temp_directory_path() / "g2d_editor_spawns_server.lua";
	ASSERT_TRUE(file.save(saved, error)) << error;
	expectSameSpawns(serverSpawns(saved), file.spawns);
	SpawnFile reread;
	ASSERT_TRUE(reread.load(saved, error)) << error;
	EXPECT_EQ(reread.spawns, file.spawns); // comments included
	EXPECT_EQ(reread.header, file.header);

	// edited: the server sees the edits
	const size_t added = file.addSpawn({30, 30, 7}, 1, 15);
	ASSERT_TRUE(file.addMonster(added, file.monsterNames.front(), 2));
	ASSERT_TRUE(file.setMonsterCount(0, 0, 5));
	ASSERT_TRUE(file.save(saved, error)) << error;
	expectSameSpawns(serverSpawns(saved), file.spawns);
	std::filesystem::remove(saved);
}
