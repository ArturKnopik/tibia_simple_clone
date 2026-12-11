#include "Core/Paths.h"

namespace g2d {

static bool isRoot(const std::filesystem::path& path)
{
	std::error_code errorCode;
	// Data/assets.json is shared by every tool; Maps/ (server, editor) or Assets/ (client) completes it.
	return std::filesystem::exists(path / "Data" / "assets.json", errorCode) &&
	       (std::filesystem::exists(path / "Maps", errorCode) || std::filesystem::exists(path / "Assets", errorCode));
}

std::filesystem::path findDataRoot(const char* argv0)
{
	namespace fs = std::filesystem;
	std::error_code errorCode;
	for (fs::path directory = fs::current_path(errorCode); !directory.empty(); directory = directory.parent_path()) {
		if (isRoot(directory)) {
			return directory;
		}
		if (directory == directory.parent_path()) {
			break;
		}
	}
	if (argv0) {
		for (fs::path directory = fs::absolute(argv0, errorCode).parent_path(); !directory.empty();
		     directory = directory.parent_path()) {
			if (isRoot(directory)) {
				return directory;
			}
			if (directory == directory.parent_path()) {
				break;
			}
		}
	}
#ifdef GAME2D_ROOT
	if (isRoot(GAME2D_ROOT)) {
		return GAME2D_ROOT;
	}
#endif
	return fs::current_path(errorCode);
}

} // namespace g2d
