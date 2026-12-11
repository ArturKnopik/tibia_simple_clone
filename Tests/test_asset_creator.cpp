// Asset Creator of the map editor: image import, selection geometry, validation of the staging list, creating and
// extending assets, conflicts, failed writes and restoring backups.
#include "AssetCreator/AssetCommitter.h"
#include "AssetCreator/AssetKinds.h"
#include "AssetCreator/ImageImport.h"
#include "AssetCreator/SelectionTool.h"

#include <SFML/Graphics/Image.hpp>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>

using namespace g2d;

namespace {

std::string readFile(const std::filesystem::path& path)
{
	std::ifstream in(path, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

void writeFile(const std::filesystem::path& path, const std::string& text)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}

void writeImage(const std::filesystem::path& path, unsigned width, unsigned height, sf::Color color)
{
	std::filesystem::create_directories(path.parent_path());
	sf::Image image({width, height}, color);
	ASSERT_TRUE(image.saveToFile(path)) << path;
}

const char* SETTINGS = R"({"settings": {"tileSize": 32}, "sheets": {"base": "Assets/Sheets/base.png"}})";
const char* ITEMS = R"({"items": [
  {"id": 1, "name": "grass", "kind": "ground", "sprite": {"sheet": "base", "x": 0, "y": 0}},
  {"id": 5, "name": "sword", "kind": "common", "sprite": {"sheet": "base", "x": 32, "y": 0}, "movable": true}
]})";
const char* OUTFITS = R"({"outfits": [
  {"id": 0, "name": "hero", "sheet": "base", "size": 32, "directions": {"north": {"x": 0, "y": 32},
   "east": {"x": 32, "y": 32}, "south": {"x": 64, "y": 32}, "west": {"x": 96, "y": 32}}}
]})";
const char* ANIMATIONS = R"({"effects": [{"id": 0, "name": "spark", "sprite": {"sheet": "base", "x": 0, "y": 0}}],
 "missiles": []})";

// A small project: Data/ with a manifest and four asset files, Assets/Sheets/base.png (128x64).
class AssetCreatorTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		const auto* test = ::testing::UnitTest::GetInstance()->current_test_info();
		root = std::filesystem::temp_directory_path() / ("g2d_asset_creator_" + std::string(test->name()));
		outside = root.string() + "_outside";
		std::filesystem::remove_all(root);
		std::filesystem::remove_all(outside);
		writeFile(root / "Data/assets.json",
		          R"({"version": 3, "files": ["assets/settings.json", "items/base.json", "assets/outfits.json", )"
		          R"("assets/animations.json"]})");
		writeFile(root / "Data/assets/settings.json", SETTINGS);
		writeFile(root / "Data/items/base.json", ITEMS);
		writeFile(root / "Data/assets/outfits.json", OUTFITS);
		writeFile(root / "Data/assets/animations.json", ANIMATIONS);
		writeImage(root / "Assets/Sheets/base.png", 128, 64, sf::Color::Red);
	}
	void TearDown() override
	{
		std::filesystem::remove_all(root);
		std::filesystem::remove_all(outside);
	}

	AssetDraft draft(const std::string& kind, int id, const std::string& name, PixelRect selection,
	                 int frameCount = 1, const std::string& imagePath = "Assets/Sheets/base.png") const
	{
		AssetDraft result;
		result.kind = kind;
		result.id = id;
		result.name = name;
		result.imagePath = imagePath;
		result.selection = selection;
		result.frameCount = frameCount;
		const AssetKind* assetKind = kinds.find(kind);
		result.properties = assetKind ? assetKind->defaultProperties() : nlohmann::ordered_json::object();
		return result;
	}

	std::unique_ptr<Assets> loadAssets() const
	{
		auto assets = std::make_unique<Assets>();
		std::string error;
		EXPECT_TRUE(assets->load(root / "Data/assets.json", error)) << error;
		return assets;
	}

	// Content of every file under Data/ except backups, to prove that nothing changed.
	std::map<std::string, std::string> dataSnapshot() const
	{
		std::map<std::string, std::string> files;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(root / "Data")) {
			const std::string relative = entry.path().lexically_relative(root / "Data").generic_string();
			if (entry.is_regular_file() && !relative.starts_with(".backups")) {
				files[relative] = readFile(entry.path());
			}
		}
		return files;
	}

	static bool mentions(const std::vector<std::string>& messages, const std::string& text)
	{
		return std::any_of(messages.begin(), messages.end(),
		                   [&](const std::string& message) { return message.find(text) != std::string::npos; });
	}

	AssetKindRegistry kinds = AssetKindRegistry::withBuiltInKinds();
	std::filesystem::path root;
	std::filesystem::path outside; // where images are picked from
};

} // namespace

// ------------------------------------------------------------------ 1. importing an image

TEST_F(AssetCreatorTest, ImportCopiesTheImageIntoAssetsAndLeavesTheOriginal)
{
	writeImage(outside / "rabbit.png", 64, 32, sf::Color::Green);
	const std::string original = readFile(outside / "rabbit.png");

	ImageImportResult result;
	std::string error;
	ASSERT_TRUE(importImage(root, outside / "rabbit.png", "Imported/Creatures", "", result, error)) << error;
	EXPECT_TRUE(result.copied);
	EXPECT_EQ(result.projectPath, "Assets/Imported/Creatures/rabbit.png");
	EXPECT_EQ(result.info.width, 64u);
	EXPECT_EQ(result.info.height, 32u);
	EXPECT_EQ(readFile(root / result.projectPath), original);
	EXPECT_EQ(readFile(outside / "rabbit.png"), original) << "the source file is not changed";
	EXPECT_FALSE(std::filesystem::exists(root / "Assets/Imported/Creatures/rabbit.png.importing"));

	// the same file again: reused; a different file with that name: never overwritten
	ASSERT_TRUE(importImage(root, outside / "rabbit.png", "Imported/Creatures", "", result, error)) << error;
	EXPECT_FALSE(result.copied);
	writeImage(outside / "other/rabbit.png", 16, 16, sf::Color::Blue);
	EXPECT_FALSE(importImage(root, outside / "other/rabbit.png", "Imported/Creatures", "", result, error));
	EXPECT_NE(error.find("already exists"), std::string::npos) << error;
	EXPECT_EQ(readFile(root / "Assets/Imported/Creatures/rabbit.png"), original);
	// ... unless it gets another name
	ASSERT_TRUE(importImage(root, outside / "other/rabbit.png", "Imported/Creatures", "rabbit_blue.png", result, error))
	    << error;
	EXPECT_EQ(result.projectPath, "Assets/Imported/Creatures/rabbit_blue.png");
}

TEST_F(AssetCreatorTest, ImportRejectsBadFormatsAndPaths)
{
	ImageImportResult result;
	std::string error;
	writeFile(outside / "notes.txt", "hello");
	EXPECT_FALSE(importImage(root, outside / "notes.txt", "Imported", "", result, error));
	EXPECT_NE(error.find("unsupported image format"), std::string::npos) << error;

	writeFile(outside / "broken.png", "this is not a png");
	EXPECT_FALSE(importImage(root, outside / "broken.png", "Imported", "", result, error));
	EXPECT_NE(error.find("not a readable image"), std::string::npos) << error;
	EXPECT_FALSE(std::filesystem::exists(root / "Assets/Imported/broken.png"));

	EXPECT_FALSE(importImage(root, outside / "missing.png", "Imported", "", result, error));
	EXPECT_NE(error.find("not found"), std::string::npos) << error;

	writeImage(outside / "ok.png", 8, 8, sf::Color::White);
	EXPECT_FALSE(importImage(root, outside / "ok.png", "../Data", "", result, error)) << "leaves Assets/";
	EXPECT_FALSE(importImage(root, outside / "ok.png", (root / "Assets").string(), "", result, error)) << "absolute";
	EXPECT_FALSE(importImage(root, outside / "ok.png", "Imported", "../ok.png", result, error));
	EXPECT_FALSE(importImage(root, outside / "ok.png", "Imported", "ok.bmp", result, error)) << "other extension";

	// an image inside Assets/ is used where it is
	ASSERT_TRUE(importImage(root, root / "Assets/Sheets/base.png", "Imported", "", result, error)) << error;
	EXPECT_FALSE(result.copied);
	EXPECT_EQ(result.projectPath, "Assets/Sheets/base.png");
}

// ------------------------------------------------------------------ selection

TEST(AssetCreatorSelection, DrawMoveAndResize)
{
	SelectionTool tool;
	const PixelRect start{32, 32, 32, 32};
	EXPECT_EQ(SelectionTool::hitTest(start, 48, 48, 2), SelectionHandle::Move);
	EXPECT_EQ(SelectionTool::hitTest(start, 10, 10, 2), SelectionHandle::Create);
	EXPECT_EQ(SelectionTool::hitTest(start, 32, 48, 2), SelectionHandle::Left);
	EXPECT_EQ(SelectionTool::hitTest(start, 64, 64, 2), SelectionHandle::BottomRight);

	// drawing a new rectangle covers every grid cell between press and pointer, in any direction
	tool.begin(start, 70, 70, 2);
	EXPECT_EQ(tool.handle(), SelectionHandle::Create);
	EXPECT_EQ(tool.drag(100, 75, 32), (PixelRect{64, 64, 64, 32}));
	EXPECT_EQ(tool.drag(40, 5, 32), (PixelRect{32, 0, 64, 96}));
	EXPECT_EQ(tool.drag(71, 71, 1), (PixelRect{70, 70, 1, 1}));
	tool.end();
	EXPECT_FALSE(tool.active());

	tool.begin(start, 40, 40, 2);
	EXPECT_EQ(tool.drag(50, 41, 1), (PixelRect{42, 33, 32, 32})) << "moves by the pointer delta";
	EXPECT_EQ(tool.drag(60, 41, 32), (PixelRect{64, 32, 32, 32})) << "snaps to the grid";

	tool.begin(start, 64, 48, 2); // right edge
	EXPECT_EQ(tool.drag(130, 0, 32), (PixelRect{32, 32, 96, 32}));
	EXPECT_EQ(tool.drag(0, 0, 32), (PixelRect{32, 32, 32, 32})) << "never smaller than one step";

	tool.begin(start, 32, 32, 2); // top-left corner
	EXPECT_EQ(tool.drag(5, 7, 1), (PixelRect{5, 7, 59, 57}));

	EXPECT_EQ(clampToImage({100, -5, 64, 16}, 128, 64), (PixelRect{64, 0, 64, 16}));
	EXPECT_EQ(clampToImage({0, 0, 500, 500}, 128, 64), (PixelRect{0, 0, 128, 64}));
	EXPECT_TRUE(rectInsideImage({96, 32, 32, 32}, 128, 64));
	EXPECT_FALSE(rectInsideImage({97, 32, 32, 32}, 128, 64));
}

TEST(AssetCreatorSelection, FramesFollowTheSelection)
{
	AssetDraft draft;
	draft.selection = {8, 4, 16, 16};
	draft.frameCount = 5;
	draft.frameColumns = 2;
	const std::vector<PixelRect> frames = draft.frameRects();
	ASSERT_EQ(frames.size(), 5u);
	EXPECT_EQ(frames[1], (PixelRect{24, 4, 16, 16}));
	EXPECT_EQ(frames[2], (PixelRect{8, 20, 16, 16}));
	EXPECT_EQ(frames[4], (PixelRect{8, 36, 16, 16}));
	EXPECT_EQ(draft.frameBounds(), (PixelRect{8, 4, 32, 48}));
}

// ------------------------------------------------------------------ 2. and 3. several assets, several types

TEST_F(AssetCreatorTest, SeveralAssetsFromOneImageAreCreated)
{
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {draft("items", 10, "red block", {0, 0, 32, 32}),
	                                draft("items", 11, "red torch", {64, 0, 32, 32}, 2)};
	list[1].frameMilliseconds = 150;
	list[1].properties["layer"] = "top";
	list[1].properties["blocking"] = true;

	const CommitPlan plan = committer.plan(list);
	ASSERT_TRUE(plan.ok()) << plan.errors.front();
	EXPECT_EQ(plan.statuses[0].state, DraftState::Ok);
	EXPECT_NE(plan.statuses[0].action.find("creates"), std::string::npos);
	EXPECT_EQ(dataSnapshot().count("items/imported.json"), 0u) << "planning writes nothing";

	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	EXPECT_EQ(report.created.size(), 2u);
	EXPECT_TRUE(report.extended.empty());
	EXPECT_TRUE(report.newSheets.empty()) << "the image is the registered sheet 'base'";

	const auto assets = loadAssets();
	const ItemType* torch = assets->items.get(11);
	ASSERT_NE(torch, nullptr);
	EXPECT_EQ(torch->file, "items/imported.json");
	EXPECT_EQ(torch->kind, ItemKind::Top);
	EXPECT_TRUE(torch->blocking);
	EXPECT_TRUE(torch->movable);
	EXPECT_EQ(torch->sprite.sheet, "base");
	ASSERT_EQ(torch->sprite.frameCount(), 2);
	EXPECT_EQ(torch->sprite.frames[1], (SpriteFrame{96, 0}));
	EXPECT_EQ(torch->sprite.frameMilliseconds, 150);
	ASSERT_NE(assets->items.get(10), nullptr);
	EXPECT_NE(readFile(root / "Data/assets.json").find("items/imported.json"), std::string::npos)
	    << "the new file is listed in the manifest";
}

TEST_F(AssetCreatorTest, AssetsOfDifferentTypesFromANewImage)
{
	writeImage(root / "Assets/Imported/creature.png", 256, 64, sf::Color::Yellow);
	const std::string image = "Assets/Imported/creature.png";
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {
	    draft("outfits", 7, "rabbit", {0, 0, 32, 32}, 8, image),     // 2 frames per direction
	    draft("effects", 3, "dust", {0, 32, 32, 32}, 4, image),      // one-shot animation
	    draft("missiles", 2, "carrot", {128, 32, 32, 32}, 1, image), // still
	    draft("items", 40, "rabbit foot", {160, 32, 32, 32}, 1, image),
	};
	list[0].frameColumns = 8;

	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	EXPECT_EQ(report.created.size(), 4u);
	ASSERT_EQ(report.newSheets.size(), 1u);
	EXPECT_EQ(report.newSheets[0], "creature: Assets/Imported/creature.png");

	const auto assets = loadAssets();
	EXPECT_EQ(assets->sheets.at("creature"), image);
	EXPECT_EQ(assets->sheetFiles.at("creature"), "assets/settings.json") << "next to the other sheets";
	const OutfitType* rabbit = assets->outfit(7);
	ASSERT_NE(rabbit, nullptr);
	EXPECT_EQ(rabbit->file, "assets/outfits.json");
	EXPECT_EQ(rabbit->sprite(0).frames, (std::vector<SpriteFrame>{{0, 0}, {32, 0}}));     // north
	EXPECT_EQ(rabbit->sprite(3).frames, (std::vector<SpriteFrame>{{192, 0}, {224, 0}})); // west
	ASSERT_NE(assets->effect(3), nullptr);
	EXPECT_EQ(assets->effect(3)->sprite.frameCount(), 4);
	ASSERT_NE(assets->missile(2), nullptr);
	EXPECT_EQ(assets->missile(2)->sprite.frames.front(), (SpriteFrame{128, 32}));
	ASSERT_NE(assets->items.get(40), nullptr);
	EXPECT_EQ(assets->items.get(40)->sprite.sheet, "creature");
	// the other definitions of the files are kept
	EXPECT_NE(assets->outfit(0), nullptr);
	EXPECT_NE(assets->effect(0), nullptr);
}

// ------------------------------------------------------------------ 4. invalid coordinates and sizes

TEST_F(AssetCreatorTest, InvalidSelectionsAreReportedAndNothingIsWritten)
{
	const auto before = dataSnapshot();
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {
	    draft("items", 10, "fine", {0, 0, 32, 32}),
	    draft("items", 11, "outside", {112, 0, 32, 32}),       // reaches x 144 of a 128 wide image
	    draft("items", 12, "negative", {-4, 0, 32, 32}),
	    draft("items", 13, "too big", {0, 0, 160, 32}),        // sprites are at most 4 tiles
	    draft("items", 14, "frames outside", {64, 0, 32, 32}, 3), // third frame at x 128
	    draft("items", 15, "no frames", {0, 0, 32, 32}, 0),
	    draft("items", 0, "reserved id", {0, 0, 32, 32}),
	    draft("effects", 300, "id too big", {0, 0, 32, 32}),
	    draft("items", 16, "missing image", {0, 0, 32, 32}, 1, "Assets/Sheets/missing.png"),
	    draft("items", 17, "image outside Assets", {0, 0, 32, 32}, 1, "Data/assets.json"),
	};
	const CommitPlan plan = committer.plan(list);
	EXPECT_FALSE(plan.ok());
	EXPECT_EQ(plan.statuses[0].state, DraftState::Ok);
	for (size_t index = 1; index < list.size(); ++index) {
		EXPECT_EQ(plan.statuses[index].state, DraftState::Error) << list[index].name;
	}
	EXPECT_TRUE(mentions(plan.statuses[1].messages, "frame 1 at 112,0 (32x32) lies outside the image"));
	EXPECT_TRUE(mentions(plan.statuses[2].messages, "starts outside the image"));
	EXPECT_TRUE(mentions(plan.statuses[3].messages, "frame size must be 1..128"));
	EXPECT_TRUE(mentions(plan.statuses[4].messages, "frame 3 at 128,0"));
	EXPECT_TRUE(mentions(plan.statuses[5].messages, "frame count"));
	EXPECT_TRUE(mentions(plan.statuses[6].messages, "id must be 1..65535"));
	EXPECT_TRUE(mentions(plan.statuses[7].messages, "id must be 0..255"));
	EXPECT_TRUE(mentions(plan.statuses[8].messages, "file not found"));
	EXPECT_TRUE(mentions(plan.statuses[9].messages, "must be inside Assets/"));
	EXPECT_TRUE(mentions(plan.errors, "Entry 2 'outside' (Item 11)")) << "errors name the entry";

	const CommitReport report = committer.commit(list);
	EXPECT_FALSE(report.success);
	EXPECT_TRUE(report.created.empty());
	EXPECT_TRUE(report.backupDirectory.empty());
	EXPECT_EQ(dataSnapshot(), before) << "the valid entry is not written alone";
}

TEST_F(AssetCreatorTest, InvalidPropertiesAndTargetFiles)
{
	writeFile(root / "Data/items/unlisted.json", R"({"items": []})");
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {draft("items", 10, "a", {0, 0, 32, 32}), draft("items", 11, "b", {0, 0, 32, 32}),
	                                draft("items", 12, "c", {0, 0, 32, 32}), draft("items", 13, "d", {0, 0, 32, 32}),
	                                draft("outfits", 9, "e", {0, 0, 32, 32}, 3), draft("weapons", 1, "f", {0, 0, 32, 32})};
	list[0].properties["layer"] = "roof";
	list[1].properties["blocking"] = "yes";
	list[2].targetFile = "../outside.json";
	list[3].targetFile = "items/unlisted.json";
	const CommitPlan plan = committer.plan(list);
	EXPECT_TRUE(mentions(plan.statuses[0].messages, "\"layer\" must be one of"));
	EXPECT_TRUE(mentions(plan.statuses[1].messages, "\"blocking\" must be true or false"));
	EXPECT_TRUE(mentions(plan.statuses[2].messages, "must be a path inside Data/"));
	EXPECT_TRUE(mentions(plan.statuses[3].messages, "is not listed in Data/assets.json"));
	EXPECT_TRUE(mentions(plan.statuses[4].messages, "cannot be split evenly over 4 directions"));
	EXPECT_TRUE(mentions(plan.statuses[5].messages, "unknown asset type 'weapons'"));
}

// ------------------------------------------------------------------ 5. repeated ids in the list

TEST_F(AssetCreatorTest, EntriesWithTheSameIdAreMergedOrRejected)
{
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {draft("items", 20, "flag", {0, 0, 32, 32}), draft("items", 20, "flag", {32, 0, 32, 32}),
	                                draft("items", 21, "box", {0, 0, 32, 32}), draft("items", 21, "crate", {0, 0, 32, 32})};
	list[0].frameCount = 1;
	const CommitPlan plan = committer.plan(list);
	EXPECT_EQ(plan.statuses[0].state, DraftState::Warning);
	EXPECT_TRUE(mentions(plan.statuses[0].messages, "entries 1, 2 share this id"));
	EXPECT_EQ(plan.statuses[3].state, DraftState::Error);
	EXPECT_TRUE(mentions(plan.statuses[3].messages, "same id as entry 3 but a different name"));
	EXPECT_FALSE(plan.ok());

	list.pop_back();
	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	EXPECT_EQ(report.created.size(), 2u) << "one asset per id";
	const auto assets = loadAssets();
	EXPECT_EQ(assets->items.get(20)->sprite.frames, (std::vector<SpriteFrame>{{0, 0}, {32, 0}}));
}

TEST_F(AssetCreatorTest, AnOutfitIsBuiltFromOneDraftPerDirection)
{
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list;
	const char* directions[] = {"south", "north", "east"};
	for (int index = 0; index < 3; ++index) {
		list.push_back(draft("outfits", 4, "scout", {index * 32, 0, 32, 32}));
		list.back().properties["direction"] = directions[index];
	}
	CommitPlan plan = committer.plan(list);
	ASSERT_FALSE(plan.ok());
	EXPECT_TRUE(mentions(plan.statuses[0].messages, "\"west\" is missing"));

	list.push_back(draft("outfits", 4, "scout", {96, 0, 32, 32}));
	list.back().properties["direction"] = "west";
	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	const auto assets = loadAssets();
	ASSERT_NE(assets->outfit(4), nullptr);
	EXPECT_EQ(assets->outfit(4)->sprite(2).frames.front(), (SpriteFrame{0, 0})); // south
	EXPECT_EQ(assets->outfit(4)->sprite(3).frames.front(), (SpriteFrame{96, 0}));
}

// ------------------------------------------------------------------ 6. and 7. ids defined in another file

TEST_F(AssetCreatorTest, AnIdFromAnotherFileExtendsTheOriginal)
{
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {draft("items", 5, "sword", {64, 0, 32, 32})};
	list[0].targetFile = "items/weapons.json"; // only for new assets
	list[0].frameMilliseconds = 300;
	const CommitPlan plan = committer.plan(list);
	ASSERT_TRUE(plan.ok()) << plan.errors.front();
	EXPECT_NE(plan.statuses[0].action.find("extends Item 5 'sword' in Data/items/base.json"), std::string::npos)
	    << plan.statuses[0].action;

	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	ASSERT_EQ(report.extended.size(), 1u);
	EXPECT_EQ(report.extended[0].file, "items/base.json");
	EXPECT_TRUE(report.created.empty());
	EXPECT_FALSE(std::filesystem::exists(root / "Data/items/weapons.json")) << "no second asset with the id";

	const auto assets = loadAssets();
	const ItemType* sword = assets->items.get(5);
	EXPECT_EQ(sword->sprite.frames, (std::vector<SpriteFrame>{{32, 0}, {64, 0}}));
	EXPECT_EQ(sword->sprite.frameMilliseconds, 300) << "a still sprite takes the timing of the new frames";
	EXPECT_TRUE(sword->movable);
	EXPECT_EQ(sword->name, "sword");

	// the same frames again: nothing to add
	const CommitReport again = committer.commit(list);
	ASSERT_TRUE(again.success);
	ASSERT_EQ(again.skipped.size(), 1u);
	EXPECT_TRUE(again.backupDirectory.empty()) << "nothing written";
}

TEST_F(AssetCreatorTest, OutfitDirectionsAreExtended)
{
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {draft("outfits", 0, "hero", {0, 0, 32, 32}, 4)}; // one walk frame per direction
	const CommitReport report = committer.commit(list);
	ASSERT_TRUE(report.success) << report.errors.front();
	ASSERT_EQ(report.extended.size(), 1u);
	const auto assets = loadAssets();
	const OutfitType* hero = assets->outfit(0);
	EXPECT_EQ(hero->sprite(0).frames, (std::vector<SpriteFrame>{{0, 32}, {0, 0}}));
	EXPECT_EQ(hero->sprite(3).frames, (std::vector<SpriteFrame>{{96, 32}, {96, 0}}));
	EXPECT_EQ(readFile(root / "Data/assets/outfits.json").find("\"sheet\":\"base\",\"size\":32,\"frames\""),
	          std::string::npos)
	    << "the directions do not repeat the outfit's sheet and size";
}

// ------------------------------------------------------------------ 8. conflicting definitions

TEST_F(AssetCreatorTest, IncompatibleDefinitionsAreConflicts)
{
	writeImage(root / "Assets/Imported/other.png", 64, 64, sf::Color::Cyan);
	const auto before = dataSnapshot();
	AssetCommitter committer(kinds, root);
	std::vector<AssetDraft> list = {
	    draft("items", 5, "sabre", {64, 0, 32, 32}),                                 // name
	    draft("items", 5, "sword", {64, 0, 32, 32}),                                 // properties
	    draft("items", 1, "grass", {0, 0, 32, 32}, 1, "Assets/Imported/other.png"),  // sheet
	    draft("effects", 0, "spark", {0, 0, 64, 64}),                                // frame size
	    draft("effects", 9, "spark", {0, 0, 32, 32}),                                // name taken by effect 0
	};
	list[1].id = 5;
	list[1].name = "sword";
	list[1].properties["blocking"] = true;
	list[2].properties["layer"] = "ground"; // like grass, so only the sheet differs
	list[2].properties["movable"] = false;
	// separate plans: entries with one id are compared with each other first
	CommitPlan plan = committer.plan({list[0]});
	EXPECT_TRUE(mentions(plan.errors, "cannot extend Item 5 'sword' defined in Data/items/base.json: the name differs"))
	    << plan.errors.front();
	plan = committer.plan({list[1]});
	EXPECT_TRUE(mentions(plan.errors, "blocking is false in the file but true in the list")) << plan.errors.front();
	plan = committer.plan({list[2]});
	EXPECT_TRUE(mentions(plan.errors, "the sheet differs ('base' in the file, 'other' in the list)"))
	    << plan.errors.front();
	plan = committer.plan({list[3]});
	EXPECT_TRUE(mentions(plan.errors, "the frame size differs (32x32 in the file, 64x64 in the list)"))
	    << plan.errors.front();
	plan = committer.plan({list[4]});
	EXPECT_TRUE(mentions(plan.errors, "the name is already used by id 0 in Data/assets/animations.json"))
	    << plan.errors.front();

	const CommitReport report = committer.commit({list[0], draft("items", 30, "fine", {0, 0, 32, 32})});
	EXPECT_FALSE(report.success);
	EXPECT_EQ(dataSnapshot(), before);
}

TEST_F(AssetCreatorTest, IdsOfUnsavedEditorItemsAreReserved)
{
	AssetCommitter committer(kinds, root);
	PlanOptions options;
	options.reservedIds["items"] = {30};
	const CommitPlan plan = committer.plan({draft("items", 30, "new", {0, 0, 32, 32})}, options);
	EXPECT_TRUE(mentions(plan.errors, "not saved yet"));
}

// ------------------------------------------------------------------ 9. failed writes

TEST_F(AssetCreatorTest, AFailedWriteRestoresEveryFile)
{
	writeImage(root / "Assets/Imported/new.png", 32, 32, sf::Color::Magenta);
	const auto before = dataSnapshot();
	AssetCommitter committer(kinds, root);
	int writes = 0;
	committer.setFileWriter([&](const std::filesystem::path& path, const nlohmann::ordered_json& content) {
		if (++writes == 3) {
			return false; // the disk is full on the third file
		}
		std::ofstream(path, std::ios::binary) << content.dump();
		return true;
	});
	// writes items/base.json (extended), items/imported.json (new), assets/settings.json (new sheet) and the manifest
	const std::vector<AssetDraft> list = {draft("items", 5, "sword", {64, 0, 32, 32}),
	                                      draft("items", 31, "gem", {0, 0, 32, 32}, 1, "Assets/Imported/new.png")};
	const CommitReport report = committer.commit(list);
	EXPECT_FALSE(report.success);
	EXPECT_TRUE(report.created.empty());
	EXPECT_TRUE(report.writtenFiles.empty());
	ASSERT_FALSE(report.errors.empty());
	EXPECT_NE(report.errors.front().find("cannot write Data/"), std::string::npos) << report.errors.front();
	EXPECT_NE(report.errors.front().find("every file was restored"), std::string::npos) << report.errors.front();
	EXPECT_EQ(dataSnapshot(), before) << "changed files are put back, new files removed";
}

// ------------------------------------------------------------------ 10. existing assets are kept

TEST_F(AssetCreatorTest, ExistingDataIsKeptAndACommitCanBeUndone)
{
	const auto before = dataSnapshot();
	AssetCommitter committer(kinds, root);
	const CommitReport report = committer.commit({draft("items", 5, "sword", {64, 0, 32, 32}),
	                                              draft("items", 60, "shield", {96, 0, 32, 32})});
	ASSERT_TRUE(report.success) << report.errors.front();
	ASSERT_FALSE(report.backupDirectory.empty());
	EXPECT_EQ(readFile(report.backupDirectory / "items/base.json"), before.at("items/base.json"));
	EXPECT_EQ(readFile(report.backupDirectory / "assets.json"), before.at("assets.json"));

	const auto assets = loadAssets();
	const ItemType* grass = assets->items.get(1);
	ASSERT_NE(grass, nullptr) << "untouched definitions stay";
	EXPECT_EQ(grass->kind, ItemKind::Ground);
	EXPECT_EQ(assets->outfits().size(), 1u);
	EXPECT_EQ(assets->effects().size(), 1u);
	EXPECT_EQ(assets->sheets.size(), 1u);

	std::string error;
	ASSERT_TRUE(AssetCommitter::restoreBackup(root, report.backupDirectory, error)) << error;
	EXPECT_EQ(dataSnapshot(), before) << "the files are back byte for byte; the created file is gone";
}

// ------------------------------------------------------------------ extending the asset types

namespace {

// A custom asset type: proves the creator is not limited to the built-in kinds.
class BannerKind : public AssetKind
{
public:
	std::string key() const override { return "banners"; }
	std::string label() const override { return "Banner"; }
	std::string description() const override { return "test"; }
	std::string defaultFile() const override { return "banners.json"; }
	int minId() const override { return 1; }
	int maxId() const override { return 10; }
	nlohmann::ordered_json defaultProperties() const override { return {{"waves", true}}; }
	std::set<int> usedIds(const Assets&) const override { return {}; }
	std::optional<ExistingAsset> findExisting(const Assets&, int) const override { return std::nullopt; }
	std::optional<int> findIdByName(const Assets&, const std::string&) const override { return std::nullopt; }
	nlohmann::ordered_json createEntry(const AssetGroup& group) const override
	{
		return {{"id", group.id}, {"name", group.name}};
	}
	ExtendResult extendEntry(nlohmann::ordered_json&, const AssetGroup&, const Assets&) const override
	{
		return ExtendResult::Unchanged;
	}
};

} // namespace

TEST_F(AssetCreatorTest, CustomKindsPlugIn)
{
	EXPECT_EQ(kinds.find("items")->nextFreeId(*loadAssets(), {2, 3}), 4) << "ids 1 and 5 are used";
	kinds.add(std::make_unique<BannerKind>());
	ASSERT_NE(kinds.find("banners"), nullptr);
	EXPECT_EQ(kinds.kinds().size(), 5u);
	AssetCommitter committer(kinds, root);
	AssetDraft banner = draft("banners", 3, "red banner", {0, 0, 32, 32});
	CommitPlan plan = committer.plan({banner});
	EXPECT_TRUE(plan.changedFiles.empty());
	// a loader that does not know the section refuses the result before anything is written
	EXPECT_TRUE(mentions(plan.errors, "would not load")) << (plan.errors.empty() ? "" : plan.errors.front());
	banner.properties["waves"] = 3;
	plan = committer.plan({banner});
	EXPECT_TRUE(mentions(plan.errors, "\"waves\" must be true or false"));

	// with the section registered the new type is written to its own file
	committer.setAssetsSetup([](Assets& assets) {
		assets.registerSection({"banners", 100, [](const nlohmann::json&, const Assets::SectionSource&) {}, {}});
	});
	banner.properties["waves"] = true;
	const CommitReport report = committer.commit({banner});
	ASSERT_TRUE(report.success) << report.errors.front();
	EXPECT_NE(readFile(root / "Data/banners.json").find("red banner"), std::string::npos);

}
