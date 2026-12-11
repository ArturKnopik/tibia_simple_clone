// Asset definitions: the manifest, merging sections from any files, validation, sprites, animation groups and
// their timers, saving from the map editor.
#include "Sprite/AnimationTimers.h"
#include "Assets/Assets.h"
#include "Core/Paths.h"

#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>

using namespace g2d;

namespace {

struct TempDir
{
	std::filesystem::path root = std::filesystem::temp_directory_path() / "g2d_test_assets";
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
	std::string read(const std::string& relativePath) const
	{
		std::ifstream in(root / relativePath, std::ios::binary);
		std::stringstream text;
		text << in.rdbuf();
		return text.str();
	}
};

// Writes the files, then a manifest listing them in the given order; returns the manifest path.
std::filesystem::path writeAssets(const TempDir& directory,
                                  const std::vector<std::pair<std::string, std::string>>& files)
{
	std::string list;
	for (const auto& [name, content] : files) {
		directory.write(name, content);
		list += (list.empty() ? "\"" : ", \"") + name + "\"";
	}
	return directory.write("assets.json", R"({"version": 3, "files": [)" + list + "]}");
}

const char* SHEETS = R"({"sheets": {"t": "t.png"}})";

std::string item(int id, const std::string& extra = "")
{
	return R"({"id": )" + std::to_string(id) + R"(, "name": "item)" + std::to_string(id) +
	       R"(", "sprite": {"sheet": "t", "x": 0, "y": 0})" + (extra.empty() ? "" : ", " + extra) + "}";
}

std::string animated(int id, int frames, int frameMilliseconds, bool synchronised = true)
{
	return R"({"id": )" + std::to_string(id) + R"(, "name": "anim)" + std::to_string(id) +
	       R"(", "sprite": {"sheet": "t", "frames": )" + std::to_string(frames) +
	       R"(, "frameMs": )" + std::to_string(frameMilliseconds) +
	       (synchronised ? "" : R"(, "isSynchronised": false)") + "}}";
}

// Loads and expects failure; returns the error.
std::string loadError(const std::filesystem::path& manifest)
{
	Assets assets;
	std::string error;
	EXPECT_FALSE(assets.load(manifest, error));
	EXPECT_TRUE(assets.items.all().empty()) << "a failed load leaves the assets empty";
	return error;
}

} // namespace

// ------------------------------------------------------------------ the shipped data

TEST(Assets, ShippedAssetsLoad)
{
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(findDataRoot() / "Data" / "assets.json", error)) << error;
	EXPECT_GE(assets.files().size(), 3u);
	EXPECT_GT(assets.items.all().size(), 30u);
	EXPECT_EQ(assets.settings.tileSize, 32);
	EXPECT_EQ(assets.settings.defaultMaxStack, DEFAULT_MAX_STACK);
	EXPECT_EQ(assets.items.maxStackOf(64), 100); // gold coin: default
	EXPECT_EQ(assets.items.maxStackOf(65), 20);  // apple: own maxStack
	EXPECT_EQ(assets.items.maxStackOf(67), 1);   // sword: not stackable
	for (const ItemType* itemType : assets.items.all()) {
		EXPECT_FALSE(itemType->file.empty()) << itemType->name;
		EXPECT_TRUE(assets.sheets.contains(itemType->sprite.sheet)) << itemType->name;
	}
	const ItemType* water = assets.items.findByName("water");
	ASSERT_NE(water, nullptr);
	EXPECT_EQ(water->sprite.frameCount(), 4);
	EXPECT_TRUE(water->sprite.isSynchronised);
	const ItemType* torch = assets.items.findByName("torch");
	ASSERT_NE(torch, nullptr);
	EXPECT_FALSE(torch->sprite.isSynchronised);
	const ItemType* corpse = assets.items.findByName("dead rat");
	ASSERT_NE(corpse, nullptr);
	EXPECT_TRUE(corpse->decays());
	EXPECT_EQ(corpse->decayTo, 93); // disappears
	// decay into another item: dead wolf -> pile of bones -> gone
	const ItemType* wolf = assets.items.findByName("dead wolf");
	const ItemType* bones = assets.items.findByName("pile of bones");
	ASSERT_NE(wolf, nullptr);
	ASSERT_NE(bones, nullptr);
	EXPECT_EQ(wolf->decayTo, bones->id);
	EXPECT_TRUE(bones->decays());
	EXPECT_EQ(bones->decayTo, NO_ITEM);

	const auto golem = assets.outfitId("golem");
	ASSERT_TRUE(golem.has_value());
	EXPECT_EQ(assets.outfit(*golem)->width(), 64);
	const auto knight = assets.outfitId("knight");
	ASSERT_TRUE(knight.has_value());
	EXPECT_EQ(assets.outfit(*knight)->sprite(0).frameCount(), 3);
	EXPECT_TRUE(assets.effectId("teleport").has_value());
	EXPECT_TRUE(assets.missileId("energy-bolt").has_value());
	EXPECT_FALSE(assets.effectId("no such effect").has_value());

	// one group per distinct (frame count, frame duration) of the looping animations
	std::set<std::pair<int, int>> timings;
	for (const ItemType* itemType : assets.items.all()) {
		if (itemType->sprite.isAnimated()) {
			timings.insert({itemType->sprite.frameCount(), itemType->sprite.frameMilliseconds});
		}
	}
	for (const AnimationType& missile : assets.missiles()) {
		if (missile.sprite.isAnimated()) {
			timings.insert({missile.sprite.frameCount(), missile.sprite.frameMilliseconds});
		}
	}
	EXPECT_EQ(assets.animationGroups().size(), timings.size());
	EXPECT_NE(assets.hash(), 0u);
}

// ------------------------------------------------------------------ merging files

TEST(Assets, SectionsMergeFromAnyFilesInAnyOrder)
{
	TempDir directory;
	// items before the sheets and the settings they rely on; outfits and items share a file; one file is empty
	const auto manifest = writeAssets(
	    directory,
	    {{"a.json", R"({"items": [)" + item(1) + R"(], "outfits": [{"id": 3, "name": "hero", "sheet": "t",
	        "directions": {"north": {"x": 0, "y": 0}, "east": {"x": 32, "y": 0}, "south": {"x": 64, "y": 0},
	                       "west": {"x": 96, "y": 0}}}]})"},
	     {"empty.json", "{}"},
	     {"b.json", R"({"missiles": [{"id": 0, "name": "arrow", "sprite": {"sheet": "t", "frames": 2}}],
	        "items": [)" + item(2, R"("stackable": true)") + "]}"},
	     {"settings.json", R"({"settings": {"tileSize": 16, "defaultMaxStack": 7}, "sheets": {"t": "t.png"}})"}});
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(manifest, error)) << error;
	EXPECT_EQ(assets.items.all().size(), 2u);
	EXPECT_EQ(assets.items.get(1)->file, "a.json");
	EXPECT_EQ(assets.items.get(2)->file, "b.json");
	EXPECT_EQ(assets.items.get(2)->maxStack, 7);      // settings from the last file apply to every file
	EXPECT_EQ(assets.items.get(1)->sprite.width, 16); // default size: the tile size
	EXPECT_EQ(assets.outfit(3)->sprite(1).frame(0).x, 32);
	EXPECT_EQ(assets.missile(0)->sprite.frame(1).x, 16); // shorthand frames: one sprite width apart
	EXPECT_TRUE(assets.effects().empty());               // no file has effects: fine
	EXPECT_EQ(assets.files(), (std::vector<std::string>{"a.json", "empty.json", "b.json", "settings.json"}));
}

TEST(Assets, ManifestOnlyListsFiles)
{
	TempDir directory;
	directory.write("s.json", SHEETS);
	EXPECT_NE(loadError(directory.write("assets.json", R"({"version": 3, "files": ["s.json"], "items": []})"))
	              .find("only lists files"),
	          std::string::npos);
	EXPECT_NE(loadError(directory.write("assets.json", R"({"version": 2, "files": ["s.json"]})")).find("version"),
	          std::string::npos);
	EXPECT_NE(loadError(directory.write("assets.json", R"({"version": 3, "files": ["missing.json"]})"))
	              .find("missing.json"),
	          std::string::npos);
}

// ------------------------------------------------------------------ validation

TEST(Assets, DuplicatesAreReportedWithBothFiles)
{
	TempDir directory;
	std::string error = loadError(
	    writeAssets(directory, {{"s.json", SHEETS}, {"a.json", R"({"items": [)" + item(5) + "]}"},
	                            {"b.json", R"({"items": [)" + item(5) + "]}"}}));
	EXPECT_NE(error.find("duplicate item id 5"), std::string::npos) << error;
	EXPECT_NE(error.find("a.json"), std::string::npos) << error;
	EXPECT_NE(error.find("b.json"), std::string::npos) << error;

	error = loadError(writeAssets(directory, {{"s.json", SHEETS}, {"x.json", SHEETS}}));
	EXPECT_NE(error.find("duplicate sheet 't'"), std::string::npos) << error;

	error = loadError(writeAssets(directory, {{"s.json", SHEETS},
	                                          {"a.json", R"({"settings": {"tileSize": 32}})"},
	                                          {"b.json", R"({"settings": {"tileSize": 16}})"}}));
	EXPECT_NE(error.find("already set in a.json"), std::string::npos) << error;

	error = loadError(writeAssets(
	    directory, {{"s.json", SHEETS},
	                {"a.json", R"({"effects": [{"id": 1, "name": "puff", "sprite": {"sheet": "t"}}]})"},
	                {"b.json", R"({"effects": [{"id": 2, "name": "puff", "sprite": {"sheet": "t"}}]})"}}));
	EXPECT_NE(error.find("duplicate effect name 'puff'"), std::string::npos) << error;
}

TEST(Assets, InvalidDefinitionsAreRejected)
{
	TempDir directory;
	const auto errorFor = [&](const std::string& items) {
		return loadError(writeAssets(directory, {{"s.json", SHEETS}, {"i.json", R"({"items": [)" + items + "]}"}}));
	};
	EXPECT_NE(errorFor(item(0)).find("item id 0 is reserved"), std::string::npos);
	EXPECT_NE(errorFor(item(1, R"("decay_to": 2)")).find("unknown field \"decay_to\""), std::string::npos);
	EXPECT_NE(errorFor(item(1, R"("decayTo": 2)")).find("needs a \"decayTime\""), std::string::npos);
	EXPECT_NE(errorFor(item(1, R"("decayTime": 100, "decayTo": 9)")).find("unknown item 9"), std::string::npos);
	EXPECT_NE(errorFor(item(1, R"("decayTime": 100, "stackable": true)")).find("stackable items cannot decay"),
	          std::string::npos);
	EXPECT_NE(errorFor(R"({"id": 1, "sprite": {"sheet": "nope"}})").find("unknown sheet 'nope'"), std::string::npos);
	EXPECT_NE(errorFor(R"({"id": 1, "sprite": {"sheet": "t", "size": 999}})").find("sprite size"),
	          std::string::npos);
	EXPECT_NE(errorFor(R"({"id": 1, "sprite": {"sheet": "t", "frames": []}})").find("frames"), std::string::npos);
	EXPECT_NE(errorFor(R"({"id": 1, "sprite": {"sheet": "t", "x": 0, "frames": [{"x": 0, "y": 0}]}})")
	              .find("either"),
	          std::string::npos);
	EXPECT_NE(errorFor(R"({"id": 1})").find("\"sprite\" is missing"), std::string::npos);

	const std::string unknownType =
	    loadError(writeAssets(directory, {{"s.json", SHEETS}, {"x.json", R"({"sounds": []})"}}));
	EXPECT_NE(unknownType.find("unknown asset type \"sounds\""), std::string::npos) << unknownType;
}

TEST(Assets, SpritesDescribeTheirRectangles)
{
	TempDir directory;
	const auto manifest = writeAssets(
	    directory,
	    {{"s.json", SHEETS},
	     {"i.json", R"({"items": [
	        {"id": 1, "sprite": {"sheet": "t", "size": [64, 32], "frames": [{"x": 10, "y": 20}, {"x": 0, "y": 96}],
	                             "frameMs": 300, "isSynchronised": false}},
	        {"id": 2, "sprite": {"sheet": "t", "size": 64, "x": 128, "y": 64}},
	        {"id": 3, "decayTime": 2500, "decayTo": 2, "sprite": {"sheet": "t"}}]})"}});
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(manifest, error)) << error;
	const SpriteDefinition& wide = assets.items.get(1)->sprite;
	EXPECT_EQ(wide.width, 64);
	EXPECT_EQ(wide.height, 32);
	EXPECT_EQ(wide.frames, (std::vector<SpriteFrame>{{10, 20}, {0, 96}}));
	EXPECT_EQ(wide.frameMilliseconds, 300);
	EXPECT_FALSE(wide.isSynchronised);
	const SpriteDefinition& still = assets.items.get(2)->sprite;
	EXPECT_EQ(still.frames, (std::vector<SpriteFrame>{{128, 64}}));
	EXPECT_EQ(still.animationGroup, NO_ANIMATION_GROUP);
	EXPECT_EQ(assets.items.get(3)->decayTime, 2500u);
	EXPECT_EQ(assets.items.get(3)->decayTo, 2);
}

// ------------------------------------------------------------------ animation groups and timers

TEST(Assets, AnimationsAreGroupedByFrameCount)
{
	TempDir directory;
	// 2-, 3- and 6-frame animations: exactly three timers, however many objects use them
	const auto manifest = writeAssets(
	    directory,
	    {{"s.json", SHEETS},
	     {"i.json", "{\"items\": [" + animated(1, 2, 100) + ", " + animated(2, 3, 100) + ", " + animated(3, 6, 100) +
	                    ", " + animated(4, 3, 100, false) + ", " + animated(5, 2, 100) + ", " + item(6) + "]}"},
	     {"e.json", R"({"effects": [{"id": 0, "name": "e", "sprite": {"sheet": "t", "frames": 5}}]})"}});
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(manifest, error)) << error;
	ASSERT_EQ(assets.animationGroups().size(), 3u); // the 5-frame effect plays once: no timer
	const auto groupOf = [&](uint16_t id) { return assets.items.get(id)->sprite.animationGroup; };
	EXPECT_EQ(groupOf(1), groupOf(5));
	EXPECT_EQ(groupOf(2), groupOf(4)); // synchronised or not, the same timer
	EXPECT_NE(groupOf(1), groupOf(2));
	EXPECT_NE(groupOf(2), groupOf(3));
	EXPECT_EQ(groupOf(6), NO_ANIMATION_GROUP);
	EXPECT_EQ(assets.animationGroups()[groupOf(3)], (AnimationGroup{6, 100}));
	EXPECT_EQ(assets.effects().front().sprite.animationGroup, NO_ANIMATION_GROUP);

	// the same frame count at another speed cannot share a timer
	assets.items.getMutable(5)->sprite.frameMilliseconds = 250;
	assets.rebuildAnimationGroups();
	EXPECT_EQ(assets.animationGroups().size(), 4u);
	EXPECT_NE(groupOf(1), groupOf(5));
}

TEST(AnimationTimers, OneTimerPerGroupDrivesEveryInstance)
{
	SpriteDefinition synchronised;
	synchronised.frames = {{0, 0}, {32, 0}, {64, 0}};
	synchronised.frameMilliseconds = 100;
	synchronised.animationGroup = 0;
	SpriteDefinition independent = synchronised;
	independent.isSynchronised = false;
	SpriteDefinition still;

	AnimationTimers timers;
	timers.reset({AnimationGroup{3, 100}});
	EXPECT_EQ(timers.timerCount(), 1u);
	timers.update(0);
	EXPECT_EQ(timers.frame(synchronised), 0);
	timers.update(99);
	EXPECT_EQ(timers.frame(synchronised), 0);
	timers.update(100);
	EXPECT_EQ(timers.frame(synchronised), 1);
	timers.update(250);
	EXPECT_EQ(timers.frame(synchronised), 2);
	timers.update(300);
	EXPECT_EQ(timers.frame(synchronised), 0); // wraps around
	EXPECT_EQ(timers.frame(synchronised, 2), 0) << "synchronised instances ignore their phase";

	// non-synchronised: every instance is shifted by its own phase, on the same timer
	EXPECT_EQ(timers.frame(independent, 1), 1);
	EXPECT_EQ(timers.frame(independent, 2), 2);
	timers.update(400);
	EXPECT_EQ(timers.frame(independent, 2), 0);
	EXPECT_EQ(timers.frame(still, 7), 0);

	// a sprite edited after the groups were built falls back to its first frame instead of a wrong one
	independent.frames.push_back({96, 0});
	EXPECT_EQ(timers.frame(independent, 1), 0);
	SpriteDefinition unknownGroup = synchronised;
	unknownGroup.animationGroup = 5;
	EXPECT_EQ(timers.frame(unknownGroup), 0);
}

TEST(AnimationTimers, RandomPhasesSpreadOverTheFrames)
{
	std::set<int> frames;
	for (int i = 0; i < 200; ++i) {
		frames.insert(randomAnimationPhase() % 4);
	}
	EXPECT_EQ(frames.size(), 4u);
}

// ------------------------------------------------------------------ extension and saving

TEST(Assets, NewAssetTypesPlugIn)
{
	TempDir directory;
	const auto manifest = writeAssets(directory, {{"s.json", SHEETS},
	                                              {"a.json", R"({"sounds": [{"name": "hit"}], "items": []})"},
	                                              {"b.json", R"({"sounds": [{"name": "step"}, {"name": "door"}]})"}});
	std::vector<std::string> sounds;
	Assets assets;
	assets.registerSection({"sounds", 60,
	                        [&](const nlohmann::json& section, const Assets::SectionSource& source) {
		                        for (const auto& sound : section) {
			                        sounds.push_back(source.file + ":" + sound.at("name").get<std::string>());
		                        }
	                        },
	                        [&] { sounds.clear(); }});
	std::string error;
	ASSERT_TRUE(assets.load(manifest, error)) << error;
	EXPECT_EQ(sounds, (std::vector<std::string>{"a.json:hit", "b.json:step", "b.json:door"}));
	ASSERT_TRUE(assets.load(manifest, error)) << error; // reloading starts from scratch
	EXPECT_EQ(sounds.size(), 3u);
}

TEST(Assets, SaveWritesItemsBackAndKeepsOtherSections)
{
	TempDir directory;
	const auto manifest = writeAssets(
	    directory,
	    {{"s.json", SHEETS},
	     {"mixed.json", R"({"missiles": [{"id": 0, "name": "arrow", "sprite": {"sheet": "t"}}], "items": [)" +
	                        animated(1, 3, 120, false) + ", " + item(2, R"("decayTime": 1000, "decayTo": 1)") +
	                        "]}"}});
	Assets assets;
	std::string error;
	ASSERT_TRUE(assets.load(manifest, error)) << error;
	ItemType extra;
	extra.id = 9;
	extra.name = "rock";
	extra.sprite = assets.defaultSprite();
	extra.sprite.sheet = "t";
	extra.file = "new/rocks.json";
	assets.items.add(extra);
	assets.sheets["u"] = "u.png"; // imported in the editor
	ASSERT_TRUE(assets.saveItems(manifest, error)) << error;

	Assets again;
	ASSERT_TRUE(again.load(manifest, error)) << error;
	EXPECT_EQ(again.files(), (std::vector<std::string>{"s.json", "mixed.json", "new/rocks.json"}));
	EXPECT_EQ(again.items.all().size(), 3u);
	EXPECT_EQ(again.items.get(9)->file, "new/rocks.json");
	EXPECT_EQ(again.items.get(1)->sprite, assets.items.get(1)->sprite);
	EXPECT_EQ(again.items.get(2)->decayTo, 1);
	EXPECT_EQ(again.missiles().size(), 1u); // the other section of the file is still there
	EXPECT_EQ(again.sheets.at("u"), "u.png");
	EXPECT_EQ(again.sheetFiles.at("u"), "s.json");
	EXPECT_NE(again.hash(), assets.hash());

	// saving unchanged data writes the same bytes
	const std::string before = directory.read("mixed.json");
	ASSERT_TRUE(again.saveItems(manifest, error)) << error;
	EXPECT_EQ(directory.read("mixed.json"), before);
}
