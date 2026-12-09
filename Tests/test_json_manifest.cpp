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
	std::filesystem::path dir = std::filesystem::temp_directory_path() / "g2d_test_manifest";
	TempDir()
	{
		std::filesystem::remove_all(dir);
		std::filesystem::create_directories(dir);
	}
	~TempDir() { std::filesystem::remove_all(dir); }
	std::filesystem::path write(const std::string& rel, const std::string& text) const
	{
		const auto p = dir / rel;
		std::filesystem::create_directories(p.parent_path());
		std::ofstream(p, std::ios::binary) << text;
		return p;
	}
};

const char* kSheets = R"("tileSize": 32, "sheets": {"t": "Assets/t.png"})";

} // namespace

TEST(JsonManifest, MainFileListsSubFilesWithOneOrManyElements)
{
	TempDir t;
	const auto main =
	    t.write("monsters.json", R"({"files": ["m/rat.json", "m/pack.json"], "monsters": [{"name": "Inline"}]})");
	t.write("m/rat.json", R"({"name": "Rat", "health": 20})");
	t.write("m/pack.json", R"({"monsters": [{"name": "Wolf"}, {"name": "Bear"}]})");
	std::vector<JsonDocument> docs;
	std::string err;
	ASSERT_TRUE(loadJsonManifest(main, docs, err)) << err;
	ASSERT_EQ(docs.size(), 3u);
	std::vector<std::string> names;
	for (const auto& d : docs) {
		for (const auto* m : jsonElements(d, "monsters")) {
			names.push_back(m->at("name").get<std::string>());
		}
	}
	EXPECT_EQ(names, (std::vector<std::string>{"Inline", "Rat", "Wolf", "Bear"}));
	EXPECT_EQ(docs[1].file, "m/rat.json");
}

TEST(JsonManifest, RejectsMissingDuplicateAndEscapingFiles)
{
	TempDir t;
	t.write("a.json", "{}");
	std::vector<JsonDocument> docs;
	std::string err;
	EXPECT_FALSE(loadJsonManifest(t.write("main.json", R"({"files": ["missing.json"]})"), docs, err));
	EXPECT_NE(err.find("missing.json"), std::string::npos) << err;
	EXPECT_FALSE(loadJsonManifest(t.write("main.json", R"({"files": ["a.json", "./a.json"]})"), docs, err));
	EXPECT_FALSE(loadJsonManifest(t.write("main.json", R"({"files": ["../a.json"]})"), docs, err));
	EXPECT_FALSE(loadJsonManifest(t.write("main.json", R"({"files": "a.json"})"), docs, err));
	t.write("bad.json", "{ not json");
	EXPECT_FALSE(loadJsonManifest(t.write("main.json", R"({"files": ["bad.json"]})"), docs, err));
	EXPECT_NE(err.find("bad.json"), std::string::npos) << err;
}

TEST(JsonManifest, ItemTypesComeFromSubFilesAndSaveBackToThem)
{
	TempDir t;
	const auto main =
	    t.write("items.json", std::string("{") + kSheets + R"(, "files": ["items/ground.json", "items/tree.json"]})");
	t.write(
	    "items/ground.json",
	    R"({"items": [{"id": 1, "name": "grass", "kind": "ground", "sheet": "t"}, {"id": 2, "name": "sand", "kind": "ground", "sheet": "t"}]})");
	t.write("items/tree.json", R"({"id": 5, "name": "tree", "kind": "bottom", "sheet": "t", "blocking": true})");
	ItemTypes types;
	std::string err;
	ASSERT_TRUE(types.load(main, err)) << err;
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
	ASSERT_TRUE(again.load(main, err)) << err;
	EXPECT_EQ(again.files, (std::vector<std::string>{"items/ground.json", "items/tree.json", "items/new.json"}));
	EXPECT_EQ(again.get(1)->file, "items/ground.json");
	EXPECT_EQ(again.get(9)->file, "items/new.json");
	EXPECT_EQ(again.all().size(), 4u);
	// the content hash covers the sub-files too
	EXPECT_NE(again.hash(), types.hash());
}

TEST(JsonManifest, DuplicateItemIdAcrossFilesNamesBothFiles)
{
	TempDir t;
	const auto main = t.write("items.json", std::string("{") + kSheets + R"(, "files": ["a.json", "b.json"]})");
	t.write("a.json", R"({"id": 1, "name": "x", "sheet": "t"})");
	t.write("b.json", R"({"id": 1, "name": "y", "sheet": "t"})");
	ItemTypes types;
	std::string err;
	EXPECT_FALSE(types.load(main, err));
	EXPECT_NE(err.find("b.json"), std::string::npos) << err;
	EXPECT_NE(err.find("a.json"), std::string::npos) << err;
}

TEST(JsonManifest, ShippedItemsAreSplitIntoSubFiles)
{
	ItemTypes types;
	std::string err;
	ASSERT_TRUE(types.load(findDataRoot() / "Data" / "items.json", err)) << err;
	EXPECT_GE(types.files.size(), 2u);
	for (const ItemType* t : types.all()) {
		EXPECT_FALSE(t->file.empty()) << t->name << " is defined inline in items.json";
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

	TempDir t;
	const auto duplicate = t.write("assets.json", R"({"sheets": {"s": "a.png"}, "outfits": [],
        "effects": [{"id": 0, "name": "a", "sheet": "s", "index": 0}, {"id": 0, "name": "b", "sheet": "s", "index": 4}],
        "missiles": []})");
	EXPECT_FALSE(Assets().load(duplicate, error));
	const auto unknownSheet = t.write("assets2.json", R"({"sheets": {}, "outfits": [], "missiles": [],
        "effects": [{"id": 0, "name": "a", "sheet": "missing", "index": 0}]})");
	EXPECT_FALSE(Assets().load(unknownSheet, error));
}
