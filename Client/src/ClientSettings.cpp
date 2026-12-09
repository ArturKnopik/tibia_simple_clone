#include "ClientSettings.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace g2d {

namespace {

using json = nlohmann::json;

template <class T>
void readValue(const json& j, const char* key, T& field)
{
	const auto it = j.find(key);
	if (it == j.end()) {
		return;
	}
	if constexpr (std::is_same_v<T, bool>) {
		if (it->is_boolean()) {
			field = it->get<bool>();
		}
	} else {
		if (it->is_number()) {
			field = it->get<T>();
		}
	}
}

json toJson(const ClientSettings& s)
{
	return json{{"hudScale", s.hudScale},
	            {"fontSize", s.fontSize},
	            {"windowOpacity", s.windowOpacity},
	            {"showFps", s.showFps},
	            {"showNames", s.showNames},
	            {"showHealthBars", s.showHealthBars},
	            {"vsync", s.vsync},
	            {"fpsLimit", s.fpsLimit},
	            {"debug", s.debug},
	            {"fullscreen", s.fullscreen},
	            {"resizableWindow", s.resizableWindow},
	            {"chatPinned", s.chatPinned}};
}

void fromJson(const json& j, ClientSettings& s)
{
	readValue(j, "hudScale", s.hudScale);
	readValue(j, "fontSize", s.fontSize);
	readValue(j, "windowOpacity", s.windowOpacity);
	readValue(j, "showFps", s.showFps);
	readValue(j, "showNames", s.showNames);
	readValue(j, "showHealthBars", s.showHealthBars);
	readValue(j, "vsync", s.vsync);
	readValue(j, "fpsLimit", s.fpsLimit);
	readValue(j, "debug", s.debug);
	readValue(j, "fullscreen", s.fullscreen);
	readValue(j, "resizableWindow", s.resizableWindow);
	readValue(j, "chatPinned", s.chatPinned);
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
	std::error_code ec;
	if (!std::filesystem::exists(file, ec)) {
		return true;
	}
	std::ifstream in(file);
	const json j = json::parse(in, nullptr, false);
	if (j.is_discarded() || !j.is_object()) {
		error = "invalid JSON in " + file.string();
		return false;
	}
	fromJson(j, out);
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
