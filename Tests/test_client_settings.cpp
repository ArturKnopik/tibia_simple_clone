// Client settings file: defaults, round trip, clamping and bad input.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "ClientSettings.h"

using namespace g2d;

namespace {

std::filesystem::path tempFile(const char* name) {
    return std::filesystem::temp_directory_path() / name;
}

void writeText(const std::filesystem::path& file, const std::string& text) {
    std::ofstream(file, std::ios::trunc) << text;
}

}  // namespace

TEST(ClientSettings, MissingFileGivesDefaults) {
    ClientSettings s;
    s.fontSize = 3;
    std::string error;
    EXPECT_TRUE(loadSettings(tempFile("g2d_no_such_settings.json"), s, error));
    EXPECT_EQ(s, ClientSettings{});
}

TEST(ClientSettings, SaveLoadRoundTrip) {
    const auto file = tempFile("g2d_settings_roundtrip.json");
    ClientSettings s;
    s.hudScale = 1.5f;
    s.fontSize = 16;
    s.windowOpacity = 60;
    s.showFps = false;
    s.showNames = false;
    s.vsync = true;
    s.fpsLimit = 120;
    s.debug = true;
    s.fullscreen = true;
    std::string error;
    ASSERT_TRUE(saveSettings(file, s, error)) << error;
    ClientSettings loaded;
    ASSERT_TRUE(loadSettings(file, loaded, error)) << error;
    EXPECT_EQ(loaded, s);
    std::filesystem::remove(file);
}

TEST(ClientSettings, ClampsAndIgnoresWrongTypes) {
    const auto file = tempFile("g2d_settings_bad.json");
    writeText(file, R"({"hudScale": 9, "fontSize": 2, "fpsLimit": 5000, "showNames": "yes", "unknown": 1})");
    ClientSettings s;
    std::string error;
    ASSERT_TRUE(loadSettings(file, s, error));
    EXPECT_FLOAT_EQ(s.hudScale, ClientSettings::MAX_HUD_SCALE);
    EXPECT_EQ(s.fontSize, ClientSettings::MIN_FONT_SIZE);
    EXPECT_EQ(s.fpsLimit, ClientSettings::MAX_FPS);
    EXPECT_TRUE(s.showNames);  // wrong type: default kept
    writeText(file, "{not json");
    EXPECT_FALSE(loadSettings(file, s, error));
    EXPECT_FALSE(error.empty());
    std::filesystem::remove(file);
}
