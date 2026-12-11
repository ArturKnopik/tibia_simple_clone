#pragma once
#include <filesystem>
#include <optional>

namespace g2d {

// The system's "open file" dialog filtered to images; blocks until it is closed. Returns nothing when the user
// cancels or the platform has no native dialog (the Asset Creator then offers its own file browser).
std::optional<std::filesystem::path> pickImageFile(const std::filesystem::path& startDirectory);
bool hasNativeFileDialog();

} // namespace g2d
