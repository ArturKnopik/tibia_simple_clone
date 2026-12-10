#include "Assets/Assets.h"

#include "Item/ItemType.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>

namespace g2d {

using json = nlohmann::json;

namespace {

AnimationType parseAnimation(const json& animationJson, const char* list)
{
	AnimationType animation;
	animation.id = animationJson.at("id").get<uint16_t>();
	animation.name = animationJson.at("name").get<std::string>();
	animation.sheet = animationJson.at("sheet").get<std::string>();
	animation.index = std::max(0, animationJson.value("index", 0));
	animation.frames = std::max(1, animationJson.value("frames", 1));
	animation.frameMilliseconds = std::max(16, animationJson.value("frameMs", 100));
	if (animation.id > 0xFF) {
		throw std::runtime_error(std::string(list) + " '" + animation.name + "': id above 255");
	}
	return animation;
}

OutfitType parseOutfit(const json& outfitJson)
{
	OutfitType outfit;
	outfit.id = outfitJson.at("id").get<uint16_t>();
	outfit.name = outfitJson.at("name").get<std::string>();
	outfit.sheet = outfitJson.at("sheet").get<std::string>();
	outfit.index = std::max(0, outfitJson.value("index", 0));
	outfit.frames = std::max(1, outfitJson.value("frames", 1));
	return outfit;
}

// Ids and names must be unique inside a list; every sheet must be declared.
template <class T>
void validate(const std::vector<T>& list, const std::map<std::string, std::string>& sheets, const char* what)
{
	std::set<uint16_t> ids;
	std::set<std::string> names;
	for (const T& entry : list) {
		if (!ids.insert(entry.id).second || !names.insert(entry.name).second) {
			throw std::runtime_error(std::string("duplicate ") + what + " '" + entry.name + "'");
		}
		if (!sheets.contains(entry.sheet)) {
			throw std::runtime_error(std::string(what) + " '" + entry.name + "': unknown sheet '" + entry.sheet + "'");
		}
	}
}

} // namespace

bool Assets::load(const std::filesystem::path& file, std::string& error)
{
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		error = "cannot open " + file.string();
		return false;
	}
	std::stringstream text;
	text << in.rdbuf();
	const std::string content = text.str();
	const json manifest = json::parse(content, nullptr, false);
	if (manifest.is_discarded() || !manifest.is_object()) {
		error = file.string() + ": invalid JSON";
		return false;
	}
	try {
		sheets = manifest.value("sheets", std::map<std::string, std::string>{});
		missileMillisecondsPerTile = std::clamp(manifest.value("missileMsPerTile", 60), 1, 1000);
		m_outfits.clear();
		m_effects.clear();
		m_missiles.clear();
		for (const json& outfitJson : manifest.value("outfits", json::array())) {
			m_outfits.push_back(parseOutfit(outfitJson));
		}
		for (const json& effectJson : manifest.value("effects", json::array())) {
			m_effects.push_back(parseAnimation(effectJson, "effect"));
		}
		for (const json& missileJson : manifest.value("missiles", json::array())) {
			m_missiles.push_back(parseAnimation(missileJson, "missile"));
		}
		validate(m_outfits, sheets, "outfit");
		validate(m_effects, sheets, "effect");
		validate(m_missiles, sheets, "missile");
	} catch (const std::exception& exception) {
		error = file.string() + ": " + exception.what();
		return false;
	}
	m_hash = fnv1a(content.data(), content.size());
	return true;
}

} // namespace g2d
