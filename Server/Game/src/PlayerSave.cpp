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
std::string quoted(const std::string& text)
{
	std::string out = "\"";
	for (unsigned char character : text) {
		switch (character) {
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
				if (character < 32) {
					out += "\\" + std::to_string(int(character));
				} else {
					out.push_back(char(character));
				}
		}
	}
	return out + "\"";
}

// {id = 1, count = 2, actionId = 3, decay = 1500, props = {["k"] = "v"}} (defaults left out). `decay` is the time
// left, in milliseconds, of a decaying item; it resumes when the player logs in again.
std::string itemFields(const Item& item, uint32_t decayMilliseconds)
{
	std::string out = "id = " + std::to_string(item.typeId);
	if (item.count != 1) {
		out += ", count = " + std::to_string(item.count);
	}
	if (item.actionId) {
		out += ", actionId = " + std::to_string(item.actionId);
	}
	if (decayMilliseconds > 0) {
		out += ", decay = " + std::to_string(decayMilliseconds);
	}
	if (!item.properties.empty()) {
		out += ", props = {";
		for (const auto& [key, value] : item.properties) {
			out += "[" + quoted(key) + "] = " + quoted(value) + ", ";
		}
		out += "}";
	}
	return out;
}

std::optional<Item> itemFromLua(const sol::table& table, const ItemTypes& types)
{
	const int id = table.get_or("id", 0);
	if (id <= 0 || id > 0xFFFF || !types.get(uint16_t(id))) {
		return std::nullopt;
	}
	Item item(uint16_t(id), uint16_t(std::clamp(table.get_or("count", 1), 1, int(types.maxStackOf(uint16_t(id))))));
	item.actionId = uint16_t(std::clamp(table.get_or("actionId", 0), 0, 0xFFFF));
	if (types.get(uint16_t(id))->decays()) {
		item.decayRemaining = uint32_t(std::clamp<int64_t>(table.get_or<int64_t>("decay", 0), 0, INT32_MAX));
	}
	if (const sol::optional<sol::table> properties = table["props"]) {
		for (const auto& [key, value] : *properties) {
			item.properties.emplace_back(key.as<std::string>(), value.as<std::string>());
		}
	}
	return item;
}

} // namespace

bool Game::loadPlayer(Player& player)
{
	const auto path = m_config.resolve(m_config.playersDirectory) / (player.name() + ".lua");
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		giveStarterItems(player); // a new character
		return false;
	}
	std::stringstream text;
	text << in.rdbuf();
	sol::state lua; // no libraries: the file only returns a table
	const sol::protected_function_result result =
	    lua.safe_script(text.str(), sol::script_pass_on_error, "@" + path.string(), sol::load_mode::text);
	if (!result.valid() || result.get_type() != sol::type::table) {
		log::warn("Player {}: the saved character is not a valid Lua table, starting fresh", player.name());
		return false;
	}
	try {
		const sol::table save = result;
		const int x = save.get_or("x", -1), y = save.get_or("y", -1), z = save.get_or("z", -1);
		if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
			throw std::runtime_error("invalid position");
		}
		player.position = Position{uint16_t(x), uint16_t(y), uint8_t(z)};
		if (const int directionValue = save.get_or("dir", 2); isValidDirection(uint8_t(directionValue))) {
			player.info.direction = static_cast<Direction>(directionValue);
		}
		if (const sol::optional<sol::table> storage = save["storage"]) {
			for (const auto& [key, value] : *storage) {
				player.storage[key.as<uint64_t>()] = value.as<int64_t>();
			}
		}
		player.experience = uint64_t(std::max<int64_t>(0, save.get_or<int64_t>("experience", 0)));
		player.level = 1;
		while (player.level < 1000 && player.experience >= experienceForLevel(player.level + 1)) {
			++player.level;
		}
		player.health = save.get_or("health", maxHealthForLevel(player.level));
		player.mana = save.get_or("mana", maxManaForLevel(player.level));
		if (const sol::optional<sol::table> inventory = save["inventory"]) {
			for (const auto& [key, value] : *inventory) {
				const sol::table entry = value.as<sol::table>();
				const size_t slot = size_t(entry.get_or("slot", -1));
				const auto item = itemFromLua(entry, m_items);
				if (!item || !player.inventory.isValidSlot(slot)) {
					log::warn("Player {}: skipped an invalid inventory entry", player.name());
					continue;
				}
				player.inventory.setSlot(slot, item);
			}
		} else {
			giveStarterItems(player); // saved before inventories existed
		}
		if (const sol::optional<sol::table> equipment = save["equipment"]) {
			for (const auto& [key, value] : *equipment) {
				EquipSlot slot{};
				const auto item = itemFromLua(value.as<sol::table>(), m_items);
				if (!item || !parseEquipSlot(key.as<std::string>(), slot)) {
					log::warn("Player {}: skipped an invalid equipment entry", player.name());
					continue;
				}
				player.equipment.setSlot(slot, item);
			}
		}
	} catch (const std::exception& exception) {
		log::warn("Player {}: cannot load the saved character ({}), starting fresh", player.name(), exception.what());
		player.storage.clear();
		player.inventory.clear();
		player.equipment.clear();
		return false;
	}
	return true;
}

void Game::savePlayer(const Player& player)
{
	if (!player.placed) {
		return;
	}
	std::string out = "-- Saved character " + player.name() + " (written by the server)\nreturn {\n";
	out += "    x = " + std::to_string(player.position.x) + ", y = " + std::to_string(player.position.y) +
	       ", z = " + std::to_string(player.position.z) + ", dir = " + std::to_string(int(player.info.direction)) +
	       ",\n";
	out += "    experience = " + std::to_string(player.experience) + ",\n";
	out += "    health = " + std::to_string(player.health) + ",\n";
	out += "    mana = " + std::to_string(player.mana) + ",\n";
	out += "    storage = {\n";
	for (const auto& [key, value] : player.storage) {
		out += "        [" + std::to_string(key) + "] = " + std::to_string(value) + ",\n";
	}
	out += "    },\n    inventory = {\n";
	for (size_t slot = 0; slot < player.inventory.slotCount(); ++slot) {
		if (const auto& item = player.inventory.slot(slot)) {
			out += "        {slot = " + std::to_string(slot) + ", " +
			       itemFields(*item, m_decay.remainingMilliseconds(*item, now())) + "},\n";
		}
	}
	out += "    },\n    equipment = {\n";
	for (size_t slot = 0; slot < EQUIP_SLOT_COUNT; ++slot) {
		if (const auto& item = player.equipment.slot(static_cast<EquipSlot>(slot))) {
			out += "        " + std::string(equipSlotName(static_cast<EquipSlot>(slot))) + " = {" +
			       itemFields(*item, m_decay.remainingMilliseconds(*item, now())) + "},\n";
		}
	}
	out += "    },\n}\n";
	const auto path = m_config.resolve(m_config.playersDirectory) / (player.name() + ".lua");
	std::ofstream file(path, std::ios::binary);
	if (file) {
		file << out;
	} else {
		log::warn("Could not save player {}", player.name());
	}
}

} // namespace g2d
