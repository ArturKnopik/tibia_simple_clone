#include "Core/Paths.h"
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
