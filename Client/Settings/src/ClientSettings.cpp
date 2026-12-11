#include "ClientSettings.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace g2d {

namespace {

using json = nlohmann::json;

template <class T>
void readValue(const json& settingsJson, const char* key, T& field)
{
	const auto found = settingsJson.find(key);
	if (found == settingsJson.end()) {
		return;
	}
	if constexpr (std::is_same_v<T, bool>) {
		if (found->is_boolean()) {
			field = found->get<bool>();
		}
	} else {
		if (found->is_number()) {
			field = found->get<T>();
		}
	}
}

json toJson(const ClientSettings& settings)
{
	return json{{"hudScale", settings.hudScale},
	            {"fontSize", settings.fontSize},
	            {"windowOpacity", settings.windowOpacity},
	            {"showFps", settings.showFps},
	            {"showNames", settings.showNames},
	            {"showHealthBars", settings.showHealthBars},
	            {"vsync", settings.vsync},
	            {"fpsLimit", settings.fpsLimit},
	            {"debug", settings.debug},
	            {"fullscreen", settings.fullscreen},
	            {"resizableWindow", settings.resizableWindow},
	            {"chatPinned", settings.chatPinned}};
}

void fromJson(const json& settingsJson, ClientSettings& settings)
{
	readValue(settingsJson, "hudScale", settings.hudScale);
	readValue(settingsJson, "fontSize", settings.fontSize);
	readValue(settingsJson, "windowOpacity", settings.windowOpacity);
	readValue(settingsJson, "showFps", settings.showFps);
	readValue(settingsJson, "showNames", settings.showNames);
	readValue(settingsJson, "showHealthBars", settings.showHealthBars);
	readValue(settingsJson, "vsync", settings.vsync);
	readValue(settingsJson, "fpsLimit", settings.fpsLimit);
	readValue(settingsJson, "debug", settings.debug);
	readValue(settingsJson, "fullscreen", settings.fullscreen);
	readValue(settingsJson, "resizableWindow", settings.resizableWindow);
	readValue(settingsJson, "chatPinned", settings.chatPinned);
}

} // namespace

void ClientSettings::clamp()
{
	hudScale = std::clamp(hudScale, MIN_HUD_SCALE, MAX_HUD_SCALE);
	fontSize = std::clamp(fontSize, MIN_FONT_SIZE, MAX_FONT_SIZE);
	windowOpacity = std::clamp(windowOpacity, MIN_OPACITY, MAX_OPACITY);
	fpsLimit = std::clamp(fpsLimit, MIN_FPS, MAX_FPS);
}

bool loadSettings(const std::filesystem::path& file, ClientSettings& out, std::string& error)
{
	out = ClientSettings{};
	std::error_code errorCode;
	if (!std::filesystem::exists(file, errorCode)) {
		return true;
	}
	std::ifstream in(file);
	const json settingsJson = json::parse(in, nullptr, false);
	if (settingsJson.is_discarded() || !settingsJson.is_object()) {
		error = "invalid JSON in " + file.string();
		return false;
	}
	fromJson(settingsJson, out);
	out.clamp();
	return true;
}

bool saveSettings(const std::filesystem::path& file, const ClientSettings& settings, std::string& error)
{
	std::ofstream out(file, std::ios::trunc);
	if (!out) {
		error = "cannot write " + file.string();
		return false;
	}
	out << toJson(settings).dump(2) << '\n';
	return bool(out);
}

} // namespace g2d
