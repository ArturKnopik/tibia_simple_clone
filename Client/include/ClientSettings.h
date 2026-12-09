#pragma once
#include <filesystem>
#include <string>

namespace g2d {

// Player settings of the game client, stored as JSON (Data/client_settings.json).
struct ClientSettings
{
	static constexpr float MIN_HUD_SCALE = 0.75f, MAX_HUD_SCALE = 2.f;
	static constexpr int MIN_FONT_SIZE = 10, MAX_FONT_SIZE = 18;
	static constexpr int MIN_OPACITY = 40, MAX_OPACITY = 100;
	static constexpr int MIN_FPS = 30, MAX_FPS = 240;

	// interface
	float hudScale = 1.f;
	int fontSize = 14;
	int windowOpacity = 92; // percent
	bool showFps = true;
	bool resizableWindow = false; // the window can be resized / maximized (fixed size otherwise)
	bool chatPinned = true;       // chat anchored in the corner (unpinned: movable, hides when idle)
	// game
	bool showNames = true;
	bool showHealthBars = true;
	bool vsync = false;
	int fpsLimit = 60;
	// debug: `debug` (or --debug) unlocks the debug options; fullscreen only applies in debug mode
	bool debug = false;
	bool fullscreen = false;

	void clamp();
	bool operator==(const ClientSettings&) const = default;
};

// Runtime-only debug options (not saved).
struct DebugOptions
{
	bool stackView = false; // F2: item stack of the tile under the mouse
	bool collision = false; // F3: collision overlay
	float zoom = 0.f;       // 0 = automatic (fit the visible area into the window)
	bool operator==(const DebugOptions&) const = default;
};

// A missing file gives the defaults and is not an error. Unknown keys and wrong types are ignored.
bool loadSettings(const std::filesystem::path& file, ClientSettings& out, std::string& error);
bool saveSettings(const std::filesystem::path& file, const ClientSettings& settings, std::string& error);

} // namespace g2d
