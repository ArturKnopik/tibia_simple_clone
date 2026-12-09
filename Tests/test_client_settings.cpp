// Client settings file: defaults, round trip, clamping and bad input.
#include "ClientSettings.h"
#include "ClientWorld.h"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

using namespace g2d;

namespace {

std::filesystem::path tempFile(const char* name) { return std::filesystem::temp_directory_path() / name; }

void writeText(const std::filesystem::path& file, const std::string& text)
{
	std::ofstream(file, std::ios::trunc) << text;
}

} // namespace

TEST(ClientSettings, MissingFileGivesDefaults)
{
	ClientSettings s;
	s.fontSize = 3;
	std::string error;
	EXPECT_TRUE(loadSettings(tempFile("g2d_no_such_settings.json"), s, error));
	EXPECT_EQ(s, ClientSettings{});
}

TEST(ClientSettings, SaveLoadRoundTrip)
{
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
	s.resizableWindow = true;
	s.chatPinned = false;
	std::string error;
	ASSERT_TRUE(saveSettings(file, s, error)) << error;
	ClientSettings loaded;
	ASSERT_TRUE(loadSettings(file, loaded, error)) << error;
	EXPECT_EQ(loaded, s);
	std::filesystem::remove(file);
}

TEST(ClientSettings, ClampsAndIgnoresWrongTypes)
{
	const auto file = tempFile("g2d_settings_bad.json");
	writeText(file, R"({"hudScale": 9, "fontSize": 2, "fpsLimit": 5000, "showNames": "yes", "unknown": 1})");
	ClientSettings s;
	std::string error;
	ASSERT_TRUE(loadSettings(file, s, error));
	EXPECT_FLOAT_EQ(s.hudScale, ClientSettings::MAX_HUD_SCALE);
	EXPECT_EQ(s.fontSize, ClientSettings::MIN_FONT_SIZE);
	EXPECT_EQ(s.fpsLimit, ClientSettings::MAX_FPS);
	EXPECT_TRUE(s.showNames); // wrong type: default kept
	writeText(file, "{not json");
	EXPECT_FALSE(loadSettings(file, s, error));
	EXPECT_FALSE(error.empty());
	std::filesystem::remove(file);
}

TEST(ClientSettings, WindowIsFixedAndChatPinnedByDefault)
{
	const ClientSettings defaults;
	EXPECT_FALSE(defaults.resizableWindow);
	EXPECT_TRUE(defaults.chatPinned);
}

// Missiles fly for a time proportional to the distance and are dropped when they arrive; effects after their frames.
TEST(ClientEffects, MissileFlightTimeAndPruning)
{
	const auto start = ClientClock::now();
	constexpr auto PER_TILE = std::chrono::milliseconds(60);
	const ClientMissile adjacent{{10, 10, 7}, {11, 10, 7}, 0, start, 60};
	const ClientMissile distant{{10, 10, 7}, {14, 13, 7}, 1, start, 60}; // 5 tiles
	const ClientMissile self{{10, 10, 7}, {10, 10, 7}, 2, start, 60};
	EXPECT_EQ(adjacent.flightTime(), PER_TILE);
	EXPECT_EQ(distant.flightTime(), PER_TILE * 5);
	EXPECT_EQ(self.flightTime(), PER_TILE); // at least one tile

	ItemTypes types;
	Assets assets;
	ClientWorld world(types, assets);
	world.missiles = {adjacent, distant};
	const auto effectTime = std::chrono::milliseconds(480);
	world.effects.push_back({{10, 10, 7}, 0, start, effectTime});
	world.pruneEffects(start + PER_TILE * 2);
	ASSERT_EQ(world.missiles.size(), 1u);
	EXPECT_EQ(world.missiles[0].type, 1);
	EXPECT_EQ(world.effects.size(), 1u);
	world.pruneEffects(start + effectTime + PER_TILE * 5);
	EXPECT_TRUE(world.missiles.empty());
	EXPECT_TRUE(world.effects.empty());
}
