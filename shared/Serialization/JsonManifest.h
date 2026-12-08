#pragma once
#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace g2d {

// Data split over several JSON files: a main file lists its sub-files in "files" (paths relative to the
// main file's directory), and every sub-file describes one element or several:
//
//   Data/monsters.json          {"files": ["monsters/rat.json", "monsters/wolf.json"]}
//   Data/monsters/rat.json      {"name": "Rat", "health": 20, ...}                  <- one element
//   Data/items/ground.json      {"items": [{"id": 1, ...}, {"id": 2, ...}]}         <- several elements
//
// The main file may also hold elements itself (in the same array key) and settings shared by all of them.
struct JsonDocument {
    std::string file;            // entry from the main file's "files" ("" = the main file itself)
    std::filesystem::path path;  // resolved path on disk
    std::string text;            // raw content (for content hashes)
    nlohmann::json json;
};

// Reads `mainFile` and every file it lists, main file first, then in list order. Fails on a missing or
// invalid file, a file listed twice, or a path leaving the main file's directory.
bool loadJsonManifest(const std::filesystem::path& mainFile, std::vector<JsonDocument>& docs, std::string& error);

// Elements described by one document: the entries of its `arrayKey` array, or, for a sub-file without that
// key, the document itself as a single element.
std::vector<const nlohmann::json*> jsonElements(const JsonDocument& doc, const char* arrayKey);

// Writes `j` to `path` (creating parent folders), one element per line for arrays of objects.
bool writeJsonFile(const std::filesystem::path& path, const nlohmann::ordered_json& j);  // keeps key order

}  // namespace g2d
