#pragma once
#include "Map/Map.h"

#include <filesystem>
#include <string>

namespace g2d {

constexpr int MAP_FORMAT_VERSION = 1;

// Versioned JSON map format shared by MapEditor (writes) and Server (reads).
// Item entries are either a bare type id or an object with id/count/actionId/transition/props.
bool loadMap(const std::filesystem::path& path, Map& map, const ItemTypes& types, std::string& error);
bool saveMap(const std::filesystem::path& path, const Map& map, std::string& error);

nlohmann::json itemToJson(const Item& item);
bool itemFromJson(const nlohmann::json& itemJson, Item& item, std::string& error);

} // namespace g2d
