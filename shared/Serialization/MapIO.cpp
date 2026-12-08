#include "Serialization/MapIO.h"

#include <fstream>
#include <sstream>

namespace g2d {

using json = nlohmann::json;

static json posToJson(const Position& p) {
    return {{"x", p.x}, {"y", p.y}, {"z", p.z}};
}
static Position posFromJson(const json& j) {
    const int x = j.at("x").get<int>(), y = j.at("y").get<int>(), z = j.at("z").get<int>();
    if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
        throw std::runtime_error("position out of range");
    }
    return {static_cast<uint16_t>(x), static_cast<uint16_t>(y), static_cast<uint8_t>(z)};
}

json itemToJson(const Item& item) {
    if (item.count == 1 && !item.actionId && !item.transition && item.props.empty()) {
        return item.typeId;
    }
    json j = {{"id", item.typeId}};
    if (item.count != 1) {
        j["count"] = item.count;
    }
    if (item.actionId) {
        j["actionId"] = item.actionId;
    }
    if (item.transition) {
        json t = posToJson(item.transition->dest);
        t["type"] = transitionTypeName(item.transition->type);
        if (!item.transition->destMap.empty()) {
            t["map"] = item.transition->destMap;
        }
        j["transition"] = t;
    }
    if (!item.props.empty()) {
        json p = json::object();
        for (auto& [k, v] : item.props) {
            p[k] = v;
        }
        j["props"] = p;
    }
    return j;
}

bool itemFromJson(const json& j, Item& item, std::string& error) {
    try {
        item = Item();
        if (j.is_number_unsigned()) {
            item.typeId = j.get<uint16_t>();
            return true;
        }
        item.typeId = j.at("id").get<uint16_t>();
        item.count = static_cast<uint8_t>(std::clamp(j.value("count", 1), 1, 255));
        item.actionId = j.value("actionId", uint16_t(0));
        if (j.contains("transition")) {
            const json& t = j["transition"];
            Transition tr;
            if (!parseTransitionType(t.at("type").get<std::string>(), tr.type)) {
                error = "bad transition type";
                return false;
            }
            tr.dest = posFromJson(t);
            tr.destMap = t.value("map", "");
            item.transition = tr;
        }
        if (j.contains("props")) {
            for (auto& [k, v] : j["props"].items()) {
                item.props.emplace_back(k, v.is_string() ? v.get<std::string>() : v.dump());
            }
        }
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

namespace {

bool checkMapFormat(const json& j, std::string& error) {
    if (j.value("format", "") != "game2d-map") {
        error = "not a game2d map";
        return false;
    }
    const int version = j.value("version", 0);
    if (version < 1 || version > MAP_FORMAT_VERSION) {
        error = "unsupported map version " + std::to_string(version);
        return false;
    }
    return true;
}

bool readMapHeader(const json& j, Map& map, std::string& error) {
    map.id = j.at("id").get<std::string>();
    map.name = j.value("name", map.id);
    map.width = j.at("width").get<uint16_t>();
    map.height = j.at("height").get<uint16_t>();
    map.spawn = posFromJson(j.at("spawn"));
    map.script = j.value("script", "");
    map.tilesets = j.value("tilesets", std::vector<std::string>{});
    map.metadata = j.value("metadata", json::object());
    if (map.id.empty()) {
        error = "map id is empty";
        return false;
    }
    return true;
}

bool readTile(const json& tj, Map& map, const ItemTypes& types, std::string& error) {
    const Position p = posFromJson(tj);
    if (!map.inBounds(p)) {
        error = "tile out of bounds " + p.str();
        return false;
    }
    Tile& tile = map.getOrCreateTile(p);
    tile.flags = tj.value("flags", uint8_t(0));
    for (const auto& ij : tj.value("items", json::array())) {
        Item item;
        if (!itemFromJson(ij, item, error)) {
            error = "tile " + p.str() + ": " + error;
            return false;
        }
        if (!types.get(item.typeId)) {
            error = "tile " + p.str() + ": unknown item id " + std::to_string(item.typeId);
            return false;
        }
        tile.addItem(item, types);
    }
    return true;
}

bool readMap(const json& j, Map& map, const ItemTypes& types, std::string& error) {
    if (!checkMapFormat(j, error)) {
        return false;
    }
    map.clear();
    if (!readMapHeader(j, map, error)) {
        return false;
    }
    for (const auto& tj : j.at("tiles")) {
        if (!readTile(tj, map, types, error)) {
            return false;
        }
    }
    if (!map.inBounds(map.spawn)) {
        error = "spawn out of bounds";
        return false;
    }
    return true;
}

}  // namespace

bool loadMap(const std::filesystem::path& path, Map& map, const ItemTypes& types, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open map " + path.string();
        return false;
    }
    const json j = json::parse(in, nullptr, false);
    if (j.is_discarded()) {
        error = "invalid JSON in " + path.string();
        return false;
    }
    try {
        return readMap(j, map, types, error);
    } catch (const std::exception& e) {
        error = std::string("map ") + path.string() + ": " + e.what();
        return false;
    }
}

namespace {

json mapHeaderJson(const Map& map) {
    json j;
    j["format"] = "game2d-map";
    j["version"] = MAP_FORMAT_VERSION;
    j["id"] = map.id;
    j["name"] = map.name;
    j["width"] = map.width;
    j["height"] = map.height;
    j["spawn"] = posToJson(map.spawn);
    if (!map.script.empty()) {
        j["script"] = map.script;
    }
    j["tilesets"] = map.tilesets;
    j["metadata"] = map.metadata;
    return j;
}

json tileJson(const Tile& t) {
    json tj = posToJson(t.position());
    if (t.flags) {
        tj["flags"] = t.flags;
    }
    json items = json::array();
    for (const auto& it : t.items()) {
        items.push_back(itemToJson(it));
    }
    tj["items"] = items;
    return tj;
}

json tilesJson(const Map& map) {
    json tiles = json::array();
    for (const Tile* t : map.sortedTiles()) {
        if (!t->items().empty() || t->flags != TILE_NONE) {
            tiles.push_back(tileJson(*t));
        }
    }
    return tiles;
}

// One tile per line: diff-friendly yet compact.
std::string formatMap(const json& header, const json& tiles) {
    std::ostringstream ss;
    ss << "{\n";
    bool first = true;
    for (const auto& [k, v] : header.items()) {
        ss << (first ? "" : ",\n") << " " << json(k).dump() << ": " << v.dump();
        first = false;
    }
    ss << ",\n \"tiles\": [\n";
    for (size_t i = 0; i < tiles.size(); ++i) {
        ss << "  " << tiles[i].dump() << (i + 1 < tiles.size() ? ",\n" : "\n");
    }
    ss << " ]\n}\n";
    return ss.str();
}

// Writes to <path>.tmp first and renames, so a failed write never destroys the old file.
bool writeFileAtomic(const std::filesystem::path& path, const std::string& text, std::string& error) {
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        if (!out) {
            error = "cannot write " + tmp.string();
            return false;
        }
        out << text;
        if (!out) {
            error = "write failed";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    return true;
}

}  // namespace

bool saveMap(const std::filesystem::path& path, const Map& map, std::string& error) {
    return writeFileAtomic(path, formatMap(mapHeaderJson(map), tilesJson(map)), error);
}

}  // namespace g2d
