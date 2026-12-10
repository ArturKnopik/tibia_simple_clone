#include "Assets/Assets.h"
#include "Core/Paths.h"
#include "Item/ItemType.h"
#include "Serialization/JsonManifest.h"

#include <fstream>
#include <gtest/gtest.h>

using namespace g2d;

namespace {

// Temporary data directory, removed when the test ends.
struct TempDir
{
	std::filesystem::path root = std::filesystem::temp_directory_path() / "g2d_test_manifest";
	TempDir()
	{
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root);
	}
	~TempDir() { std::filesystem::remove_all(root); }
	std::filesystem::path write(const std::string& relativePath, const std::string& text) const
	{
		const auto path = root / relativePath;
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
		return path;
	}
};

const char* kSheets = R"("tileSize": 32, "sheets": {"t": "Assets/t.png"})";

} // namespace

TEST(JsonManifest, MainFileListsSubFilesWithOneOrManyElements)
{
	TempDir directory;
	const auto main = directory.write("monsters.json",
	                                  R"({"files": ["m/rat.json", "m/pack.json"], "monsters": [{"name": "Inline"}]})");
	directory.write("m/rat.json", R"({"name": "Rat", "health": 20})");
	directory.write("m/pack.json", R"({"monsters": [{"name": "Wolf"}, {"name": "Bear"}]})");
	std::vector<JsonDocument> docs;
	std::string error;
	ASSERT_TRUE(loadJsonManifest(main, docs, error)) << error;
	ASSERT_EQ(docs.size(), 3u);
	std::vector<std::string> names;
	for (const auto& document : docs) {
		for (const auto* monster : jsonElements(document, "monsters")) {
			names.push_back(monster->at("name").get<std::string>());
		}
	}
	EXPECT_EQ(names, (std::vector<std::string>{"Inline", "Rat", "Wolf", "Bear"}));
	EXPECT_EQ(docs[1].file, "m/rat.json");
}

TEST(JsonManifest, RejectsMissingDuplicateAndEscapingFiles)
{
	TempDir directory;
	directory.write("a.json", "{}");
	std::vector<JsonDocument> docs;
	std::string error;
	EXPECT_FALSE(loadJsonManifest(directory.write("main.json", R"({"files": ["missing.json"]})"), docs, error));
	EXPECT_NE(error.find("missing.json"), std::string::npos) << error;
	EXPECT_FALSE(loadJsonManifest(directory.write("main.json", R"({"files": ["a.json", "./a.json"]})"), docs, error));
	EXPECT_FALSE(loadJsonManifest(directory.write("main.json", R"({"files": ["../a.json"]})"), docs, error));
	EXPECT_FALSE(loadJsonManifest(directory.write("main.json", R"({"files": "a.json"})"), docs, error));
	directory.write("bad.json", "{ not json");
	EXPECT_FALSE(loadJsonManifest(directory.write("main.json", R"({"files": ["bad.json"]})"), docs, error));
	EXPECT_NE(error.find("bad.json"), std::string::npos) << error;
}

TEST(JsonManifest, ItemTypesComeFromSubFilesAndSaveBackToThem)
{
	TempDir directory;
	const auto main = directory.write(
	    "items.json", std::string("{") + kSheets + R"(, "files": ["items/ground.json", "items/tree.json"]})");
	directory.write(
	    "items/ground.json",
	    R"({"items": [{"id": 1, "name": "grass", "kind": "ground", "sheet": "t"}, {"id": 2, "name": "sand", "kind": "ground", "sheet": "t"}]})");
	directory.write("items/tree.json",
	                R"({"id": 5, "name": "tree", "kind": "bottom", "sheet": "t", "blocking": true})");
	ItemTypes types;
	std::string error;
	ASSERT_TRUE(types.load(main, error)) << error;
	ASSERT_EQ(types.all().size(), 3u);
	EXPECT_EQ(types.get(2)->file, "items/ground.json");
	EXPECT_EQ(types.get(5)->file, "items/tree.json");
	EXPECT_TRUE(types.get(5)->blocking);

	ItemType extra;
	extra.id = 9;
	extra.name = "rock";
	extra.sprite.sheet = "t";
	extra.file = "items/new.json";
	types.add(extra);
	ASSERT_TRUE(types.save(main));

	ItemTypes again;
	ASSERT_TRUE(again.load(main, error)) << error;
	EXPECT_EQ(again.files, (std::vector<std::string>{"items/ground.json", "items/tree.json", "items/new.json"}));
	EXPECT_EQ(again.get(1)->file, "items/ground.json");
	EXPECT_EQ(again.get(9)->file, "items/new.json");
	EXPECT_EQ(again.all().size(), 4u);
	// the content hash covers the sub-files too
	EXPECT_NE(again.hash(), types.hash());
}

TEST(JsonManifest, DuplicateItemIdAcrossFilesNamesBothFiles)
{
	TempDir directory;
	const auto main = directory.write("items.json", std::string("{") + kSheets + R"(, "files": ["a.json", "b.json"]})");
	directory.write("a.json", R"({"id": 1, "name": "x", "sheet": "t"})");
	directory.write("b.json", R"({"id": 1, "name": "y", "sheet": "t"})");
	ItemTypes types;
	std::string error;
	EXPECT_FALSE(types.load(main, error));
	EXPECT_NE(error.find("b.json"), std::string::npos) << error;
	EXPECT_NE(error.find("a.json"), std::string::npos) << error;
}

TEST(JsonManifest, ShippedItemsAreSplitIntoSubFiles)
{
	ItemTypes types;
	std::string error;
	ASSERT_TRUE(types.load(findDataRoot() / "Data" / "items.json", error)) << error;
	EXPECT_GE(types.files.size(), 2u);
	for (const ItemType* itemType : types.all()) {
		EXPECT_FALSE(itemType->file.empty()) << itemType->name << " is defined inline in items.json";
	}
}

// Data/assets.json: outfits, effects and missiles by id and name; ids and names are unique.
TEST(Assets, LoadsTheAssetIndex)
{
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(findDataRoot() / "Data" / "assets.json", error)) << error;
	ASSERT_TRUE(assets.effectId("teleport").has_value());
	ASSERT_TRUE(assets.missileId("energy-bolt").has_value());
	const auto knight = assets.outfitId("knight");
	ASSERT_TRUE(knight.has_value());
	const OutfitType* outfit = assets.outfit(*knight);
	ASSERT_NE(outfit, nullptr);
	EXPECT_EQ(outfit->cell(1, 0), outfit->index + outfit->frames); // east: the second row of frames
	EXPECT_FALSE(assets.effectId("no such effect").has_value());
	EXPECT_TRUE(assets.sheets.contains(outfit->sheet));

	TempDir directory;
	const auto duplicate = directory.write("assets.json", R"({"sheets": {"s": "a.png"}, "outfits": [],
        "effects": [{"id": 0, "name": "a", "sheet": "s", "index": 0}, {"id": 0, "name": "b", "sheet": "s", "index": 4}],
        "missiles": []})");
	EXPECT_FALSE(Assets().load(duplicate, error));
	const auto unknownSheet = directory.write("assets2.json", R"({"sheets": {}, "outfits": [], "missiles": [],
        "effects": [{"id": 0, "name": "a", "sheet": "missing", "index": 0}]})");
	EXPECT_FALSE(Assets().load(unknownSheet, error));
}
