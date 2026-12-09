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

AnimationType parseAnimation(const json& j, const char* list)
{
	AnimationType a;
	a.id = j.at("id").get<uint16_t>();
	a.name = j.at("name").get<std::string>();
	a.sheet = j.at("sheet").get<std::string>();
	a.index = std::max(0, j.value("index", 0));
	a.frames = std::max(1, j.value("frames", 1));
	a.frameMs = std::max(16, j.value("frameMs", 100));
	if (a.id > 0xFF) {
		throw std::runtime_error(std::string(list) + " '" + a.name + "': id above 255");
	}
	return a;
}

OutfitType parseOutfit(const json& j)
{
	OutfitType o;
	o.id = j.at("id").get<uint16_t>();
	o.name = j.at("name").get<std::string>();
	o.sheet = j.at("sheet").get<std::string>();
	o.index = std::max(0, j.value("index", 0));
	o.frames = std::max(1, j.value("frames", 1));
	return o;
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
	const json j = json::parse(content, nullptr, false);
	if (j.is_discarded() || !j.is_object()) {
		error = file.string() + ": invalid JSON";
		return false;
	}
	try {
		sheets = j.value("sheets", std::map<std::string, std::string>{});
		missileMsPerTile = std::clamp(j.value("missileMsPerTile", 60), 1, 1000);
		m_outfits.clear();
		m_effects.clear();
		m_missiles.clear();
		for (const json& o : j.value("outfits", json::array())) {
			m_outfits.push_back(parseOutfit(o));
		}
		for (const json& e : j.value("effects", json::array())) {
			m_effects.push_back(parseAnimation(e, "effect"));
		}
		for (const json& m : j.value("missiles", json::array())) {
			m_missiles.push_back(parseAnimation(m, "missile"));
		}
		validate(m_outfits, sheets, "outfit");
		validate(m_effects, sheets, "effect");
		validate(m_missiles, sheets, "missile");
	} catch (const std::exception& e) {
		error = file.string() + ": " + e.what();
		return false;
	}
	m_hash = fnv1a(content.data(), content.size());
	return true;
}

} // namespace g2d
