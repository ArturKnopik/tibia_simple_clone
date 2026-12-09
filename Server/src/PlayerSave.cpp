// Characters are saved as Lua data files: Data/players/<name>.lua = "return { ... }" (part of Game).
#define SOL_ALL_SAFETIES_ON 1
#define SOL_LUAJIT 1
#include "Core/Log.h"
#include "Game.h"

#include <fstream>
#include <sol/sol.hpp>
#include <sstream>

namespace g2d {

namespace {

// A Lua string literal.
std::string quoted(const std::string& s)
{
	std::string out = "\"";
	for (unsigned char ch : s) {
		switch (ch) {
			case '"':
				out += "\\\"";
				break;
			case '\\':
				out += "\\\\";
				break;
			case '\n':
				out += "\\n";
				break;
			case '\r':
				out += "\\r";
				break;
			default:
				if (ch < 32) {
					out += "\\" + std::to_string(int(ch));
				} else {
					out.push_back(char(ch));
				}
		}
	}
	return out + "\"";
}

// {id = 1, count = 2, actionId = 3, props = {["k"] = "v"}} (defaults left out).
std::string itemFields(const Item& item)
{
	std::string out = "id = " + std::to_string(item.typeId);
	if (item.count != 1) {
		out += ", count = " + std::to_string(item.count);
	}
	if (item.actionId) {
		out += ", actionId = " + std::to_string(item.actionId);
	}
	if (!item.props.empty()) {
		out += ", props = {";
		for (const auto& [key, value] : item.props) {
			out += "[" + quoted(key) + "] = " + quoted(value) + ", ";
		}
		out += "}";
	}
	return out;
}

std::optional<Item> itemFromLua(const sol::table& t, const ItemTypes& types)
{
	const int id = t.get_or("id", 0);
	if (id <= 0 || id > 0xFFFF || !types.get(uint16_t(id))) {
		return std::nullopt;
	}
	Item item(uint16_t(id), uint16_t(std::clamp(t.get_or("count", 1), 1, int(types.maxStackOf(uint16_t(id))))));
	item.actionId = uint16_t(std::clamp(t.get_or("actionId", 0), 0, 0xFFFF));
	if (const sol::optional<sol::table> props = t["props"]) {
		for (const auto& [key, value] : *props) {
			item.props.emplace_back(key.as<std::string>(), value.as<std::string>());
		}
	}
	return item;
}

} // namespace

bool Game::loadPlayer(Player& p)
{
	const auto path = m_config.resolve(m_config.playersDir) / (p.name() + ".lua");
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		giveStarterItems(p); // a new character
		return false;
	}
	std::stringstream text;
	text << in.rdbuf();
	sol::state lua; // no libraries: the file only returns a table
	const sol::protected_function_result result =
	    lua.safe_script(text.str(), sol::script_pass_on_error, "@" + path.string(), sol::load_mode::text);
	if (!result.valid() || result.get_type() != sol::type::table) {
		log::warn("Player {}: the saved character is not a valid Lua table, starting fresh", p.name());
		return false;
	}
	try {
		const sol::table save = result;
		const int x = save.get_or("x", -1), y = save.get_or("y", -1), z = save.get_or("z", -1);
		if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
			throw std::runtime_error("invalid position");
		}
		p.pos = Position{uint16_t(x), uint16_t(y), uint8_t(z)};
		if (const int d = save.get_or("dir", 2); isValidDirection(uint8_t(d))) {
			p.info.dir = static_cast<Direction>(d);
		}
		if (const sol::optional<sol::table> storage = save["storage"]) {
			for (const auto& [key, value] : *storage) {
				p.storage[key.as<std::string>()] = value.as<int64_t>();
			}
		}
		p.experience = uint64_t(std::max<int64_t>(0, save.get_or<int64_t>("experience", 0)));
		p.level = 1;
		while (p.level < 1000 && p.experience >= experienceForLevel(p.level + 1)) {
			++p.level;
		}
		p.health = save.get_or("health", maxHealthForLevel(p.level));
		if (const sol::optional<sol::table> inventory = save["inventory"]) {
			for (const auto& [key, value] : *inventory) {
				const sol::table entry = value.as<sol::table>();
				const size_t slot = size_t(entry.get_or("slot", -1));
				const auto item = itemFromLua(entry, m_items);
				if (!item || !p.inventory.isValidSlot(slot)) {
					log::warn("Player {}: skipped an invalid inventory entry", p.name());
					continue;
				}
				p.inventory.setSlot(slot, item);
			}
		} else {
			giveStarterItems(p); // saved before inventories existed
		}
		if (const sol::optional<sol::table> equipment = save["equipment"]) {
			for (const auto& [key, value] : *equipment) {
				EquipSlot slot{};
				const auto item = itemFromLua(value.as<sol::table>(), m_items);
				if (!item || !parseEquipSlot(key.as<std::string>(), slot)) {
					log::warn("Player {}: skipped an invalid equipment entry", p.name());
					continue;
				}
				p.equipment.setSlot(slot, item);
			}
		}
	} catch (const std::exception& e) {
		log::warn("Player {}: cannot load the saved character ({}), starting fresh", p.name(), e.what());
		p.storage.clear();
		p.inventory.clear();
		p.equipment.clear();
		return false;
	}
	return true;
}

void Game::savePlayer(const Player& p)
{
	if (!p.placed) {
		return;
	}
	std::string out = "-- Saved character " + p.name() + " (written by the server)\nreturn {\n";
	out += "    x = " + std::to_string(p.pos.x) + ", y = " + std::to_string(p.pos.y) +
	       ", z = " + std::to_string(p.pos.z) + ", dir = " + std::to_string(int(p.info.dir)) + ",\n";
	out += "    experience = " + std::to_string(p.experience) + ",\n";
	out += "    health = " + std::to_string(p.health) + ",\n";
	out += "    storage = {\n";
	for (const auto& [key, value] : p.storage) {
		out += "        [" + quoted(key) + "] = " + std::to_string(value) + ",\n";
	}
	out += "    },\n    inventory = {\n";
	for (size_t slot = 0; slot < p.inventory.slotCount(); ++slot) {
		if (const auto& item = p.inventory.slot(slot)) {
			out += "        {slot = " + std::to_string(slot) + ", " + itemFields(*item) + "},\n";
		}
	}
	out += "    },\n    equipment = {\n";
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (const auto& item = p.equipment.slot(static_cast<EquipSlot>(slot))) {
			out += "        " + std::string(equipSlotName(static_cast<EquipSlot>(slot))) + " = {" + itemFields(*item) +
			       "},\n";
		}
	}
	out += "    },\n}\n";
	const auto path = m_config.resolve(m_config.playersDir) / (p.name() + ".lua");
	std::ofstream file(path, std::ios::binary);
	if (file) {
		file << out;
	} else {
		log::warn("Could not save player {}", p.name());
	}
}

} // namespace g2d
