// Stage 1 of the Asset Creator: bringing a picked image into the project's Assets folder.
#include "AssetCreator/ImageImport.h"

#include <SFML/Graphics/Image.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace g2d {

namespace {

std::string lowerCase(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(),
	               [](unsigned char character) { return char(std::tolower(character)); });
	return text;
}

bool sameFileContent(const std::filesystem::path& first, const std::filesystem::path& second)
{
	std::error_code errorCode;
	if (std::filesystem::file_size(first, errorCode) != std::filesystem::file_size(second, errorCode) || errorCode) {
		return false;
	}
	std::ifstream firstStream(first, std::ios::binary), secondStream(second, std::ios::binary);
	return std::equal(std::istreambuf_iterator<char>(firstStream), std::istreambuf_iterator<char>(),
	                  std::istreambuf_iterator<char>(secondStream), std::istreambuf_iterator<char>());
}

// A relative folder name that does not climb out of its parent.
bool isSafeRelativePath(const std::filesystem::path& path)
{
	if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
		return false;
	}
	for (const std::filesystem::path& part : path) {
		if (part == "..") {
			return false;
		}
	}
	return true;
}

} // namespace

const std::vector<std::string>& supportedImageExtensions()
{
	static const std::vector<std::string> extensions = {".png", ".bmp", ".tga", ".jpg", ".jpeg", ".gif"};
	return extensions;
}

bool hasSupportedImageExtension(const std::filesystem::path& file)
{
	const std::string extension = lowerCase(file.extension().string());
	const auto& extensions = supportedImageExtensions();
	return std::find(extensions.begin(), extensions.end(), extension) != extensions.end();
}

bool inspectImage(const std::filesystem::path& file, ImageInfo& info, std::string& error)
{
	std::error_code errorCode;
	if (!std::filesystem::is_regular_file(file, errorCode)) {
		error = "file not found: " + file.string();
		return false;
	}
	if (!hasSupportedImageExtension(file)) {
		error = "unsupported image format '" + file.extension().string() + "' (use PNG, BMP, TGA, JPG or GIF): " +
		        file.string();
		return false;
	}
	sf::Image image;
	if (!image.loadFromFile(file)) {
		error = "the file is not a readable image: " + file.string();
		return false;
	}
	info = {image.getSize().x, image.getSize().y};
	if (info.width == 0 || info.height == 0) {
		error = "the image is empty: " + file.string();
		return false;
	}
	return true;
}

bool isInsideDirectory(const std::filesystem::path& path, const std::filesystem::path& directory)
{
	const std::filesystem::path normalisedPath = std::filesystem::absolute(path).lexically_normal();
	const std::filesystem::path normalisedDirectory = std::filesystem::absolute(directory).lexically_normal();
	const std::filesystem::path relative = normalisedPath.lexically_relative(normalisedDirectory);
	return !relative.empty() && relative != "." && isSafeRelativePath(relative);
}

std::string projectRelativePath(const std::filesystem::path& root, const std::filesystem::path& path)
{
	return std::filesystem::absolute(path)
	    .lexically_normal()
	    .lexically_relative(std::filesystem::absolute(root).lexically_normal())
	    .generic_string();
}

bool importImage(const std::filesystem::path& root, const std::filesystem::path& source,
                 const std::string& assetsFolder, const std::string& fileName, ImageImportResult& result,
                 std::string& error)
{
	result = {};
	if (!inspectImage(source, result.info, error)) {
		return false;
	}
	const std::filesystem::path assetsDirectory = root / ASSETS_FOLDER;
	if (isInsideDirectory(source, assetsDirectory)) {
		result.projectPath = projectRelativePath(root, source); // already part of the project
		return true;
	}
	if (!isSafeRelativePath(assetsFolder)) {
		error = "the destination folder must be a folder inside Assets/: '" + assetsFolder + "'";
		return false;
	}
	const std::filesystem::path name = fileName.empty() ? source.filename() : std::filesystem::path(fileName);
	if (name.empty() || name.has_parent_path() || !isSafeRelativePath(name)) {
		error = "invalid file name '" + name.string() + "'";
		return false;
	}
	if (lowerCase(name.extension().string()) != lowerCase(source.extension().string())) {
		error = "the file name must keep the extension " + source.extension().string();
		return false;
	}
	const std::filesystem::path destination = (assetsDirectory / assetsFolder / name).lexically_normal();
	if (!isInsideDirectory(destination, assetsDirectory)) {
		error = "the destination leaves Assets/: " + destination.string();
		return false;
	}
	result.projectPath = projectRelativePath(root, destination);
	std::error_code errorCode;
	if (std::filesystem::exists(destination, errorCode)) {
		if (sameFileContent(source, destination)) {
			return true; // the same image was imported before
		}
		error = result.projectPath + " already exists with a different content; choose another file name";
		return false;
	}
	std::filesystem::create_directories(destination.parent_path(), errorCode);
	if (errorCode) {
		error = "cannot create the folder " + destination.parent_path().string() + ": " + errorCode.message();
		return false;
	}
	// copy next to the destination first, so a failed copy never leaves a half-written image behind
	std::filesystem::path temporary = destination;
	temporary += ".importing";
	std::filesystem::remove(temporary, errorCode);
	if (!std::filesystem::copy_file(source, temporary, errorCode)) {
		std::filesystem::remove(temporary, errorCode);
		error = "cannot copy " + source.string() + " to " + destination.string() + ": " + errorCode.message();
		return false;
	}
	std::filesystem::rename(temporary, destination, errorCode);
	if (errorCode) {
		const std::string reason = errorCode.message();
		std::filesystem::remove(temporary, errorCode);
		error = "cannot create " + destination.string() + ": " + reason;
		return false;
	}
	ImageInfo copiedInfo;
	if (!inspectImage(destination, copiedInfo, error)) {
		std::filesystem::remove(destination, errorCode);
		return false;
	}
	result.copied = true;
	return true;
}

std::vector<std::string> assetSubfolders(const std::filesystem::path& root)
{
	std::vector<std::string> folders;
	std::error_code errorCode;
	const std::filesystem::path assetsDirectory = root / ASSETS_FOLDER;
	for (auto entry = std::filesystem::recursive_directory_iterator(assetsDirectory, errorCode);
	     !errorCode && entry != std::filesystem::recursive_directory_iterator(); entry.increment(errorCode)) {
		if (entry->is_directory(errorCode)) {
			folders.push_back(entry->path().lexically_relative(assetsDirectory).generic_string());
		}
	}
	std::sort(folders.begin(), folders.end());
	return folders;
}

std::vector<std::string> projectImages(const std::filesystem::path& root)
{
	std::vector<std::string> images;
	std::error_code errorCode;
	for (auto entry = std::filesystem::recursive_directory_iterator(root / ASSETS_FOLDER, errorCode);
	     !errorCode && entry != std::filesystem::recursive_directory_iterator(); entry.increment(errorCode)) {
		if (entry->is_regular_file(errorCode) && hasSupportedImageExtension(entry->path())) {
			images.push_back(projectRelativePath(root, entry->path()));
		}
	}
	std::sort(images.begin(), images.end());
	return images;
}

} // namespace g2d
