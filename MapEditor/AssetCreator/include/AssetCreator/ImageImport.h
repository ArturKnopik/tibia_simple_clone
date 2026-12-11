#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace g2d {

constexpr const char* ASSETS_FOLDER = "Assets"; // images of the game, relative to the project root

struct ImageInfo
{
	unsigned width = 0;
	unsigned height = 0;
};

// File extensions the sprite sheets can be read from (lower case, with the dot).
const std::vector<std::string>& supportedImageExtensions();
bool hasSupportedImageExtension(const std::filesystem::path& file);

// Reads the image to check that it can be decoded; fills its size.
bool inspectImage(const std::filesystem::path& file, ImageInfo& info, std::string& error);

// `path` lies inside `directory` (both made absolute and normalised; no file system access).
bool isInsideDirectory(const std::filesystem::path& path, const std::filesystem::path& directory);
// `path` relative to `root` with forward slashes, as asset files store it.
std::string projectRelativePath(const std::filesystem::path& root, const std::filesystem::path& path);

struct ImageImportResult
{
	std::string projectPath; // relative to the project root, e.g. "Assets/Imported/rabbit.png"
	ImageInfo info;
	bool copied = false; // false when the image already was in place (inside Assets/, or an identical copy)
};

// Puts a picked image under <root>/Assets/<assetsFolder>/<fileName> without touching the original:
// - an image already inside Assets/ is used where it is;
// - an identical file at the destination is reused;
// - a different file at the destination is never overwritten (error: choose another name).
// The folder must stay inside Assets/ and the file must be an image that can be decoded.
bool importImage(const std::filesystem::path& root, const std::filesystem::path& source,
                 const std::string& assetsFolder, const std::string& fileName, ImageImportResult& result,
                 std::string& error);

// Sub-folders of <root>/Assets (relative, forward slashes), for the destination picker.
std::vector<std::string> assetSubfolders(const std::filesystem::path& root);
// Every supported image under <root>/Assets (project-relative paths).
std::vector<std::string> projectImages(const std::filesystem::path& root);

} // namespace g2d
