#include "Core/Paths.h"

namespace g2d {

static bool isRoot(const std::filesystem::path& p) {
    std::error_code ec;
    // Data/items.json is shared by every tool; Maps/ (server, editor) or Assets/ (client) completes it.
    return std::filesystem::exists(p / "Data" / "items.json", ec) &&
           (std::filesystem::exists(p / "Maps", ec) || std::filesystem::exists(p / "Assets", ec));
}

std::filesystem::path findDataRoot(const char* argv0) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::path p = fs::current_path(ec); !p.empty(); p = p.parent_path()) {
        if (isRoot(p)) {
            return p;
        }
        if (p == p.parent_path()) {
            break;
        }
    }
    if (argv0) {
        for (fs::path p = fs::absolute(argv0, ec).parent_path(); !p.empty(); p = p.parent_path()) {
            if (isRoot(p)) {
                return p;
            }
            if (p == p.parent_path()) {
                break;
            }
        }
    }
#ifdef GAME2D_ROOT
    if (isRoot(GAME2D_ROOT)) {
        return GAME2D_ROOT;
    }
#endif
    return fs::current_path(ec);
}

}  // namespace g2d
