#pragma once
#include <filesystem>

namespace g2d {

// Locates the project data root (the directory containing Data/ and Maps/).
// Searches the working directory, then parents of the executable, then the compile-time source dir.
std::filesystem::path findDataRoot(const char* argv0 = nullptr);

}  // namespace g2d
