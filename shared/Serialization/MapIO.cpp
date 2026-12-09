#include "Serialization/MapIO.h"

#include <fstream>
#include <sstream>
#include <unordered_map>

namespace g2d {

using json = nlohmann::json;

static json posToJson(const Position& p) { return {{"x", p.x}, {"y", p.y}, {"z", p.z}}; }
static Position posFromJson(const json& j)
{
	const int x = j.at("x").get<int>(), y = j.at("y").get<int>(), z = j.at("z").get<int>();
	if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
		throw std::runtime_error("position out of range");
	}
	return {static_cast<uint16_t>(x), static_cast<uint16_t>(y), static_cast<uint8_t>(z)};
}

json itemToJson(const Item& item)
{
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

bool itemFromJson(const json& j, Item& item, std::string& error)
{
	try {
		item = Item();
		if (j.is_number_unsigned()) {
			item.typeId = j.get<uint16_t>();
			return true;
		}
		item.typeId = j.at("id").get<uint16_t>();
		item.count = static_cast<uint16_t>(std::clamp(j.value("count", 1), 1, int(UINT16_MAX)));
		item.actionId = j.value("actionId", uint16_t(0));
		if (j.contains("transition")) {
			const json& t = j["transition"];
			Transition tr;
			if (!parseTransitionType(t.at("type").get<std::string>(), tr.type)) {
				error = "bad transition type";
				return false;
			}
			tr.dest = posFromJson(t);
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

namespace key {
constexpr const char* FORMAT = "format";
constexpr const char* VERSION = "version";
constexpr const char* PERMANENT_CHUNKS = "permanentChunks";
constexpr const char* TILES = "tiles";
} // namespace key

constexpr const char* MAP_FORMAT_NAME = "game2d-map";

bool checkMapFormat(const json& j, std::string& error)
{
	if (j.value(key::FORMAT, "") != MAP_FORMAT_NAME) {
		error = "not a game2d map";
		return false;
	}
	const int version = j.value(key::VERSION, 0);
	if (version < 1 || version > MAP_FORMAT_VERSION) {
		error = "unsupported map version " + std::to_string(version);
		return false;
	}
	return true;
}

// Legacy files carry "width"/"height": the world is unbounded now, so they are ignored on read.
bool readMapHeader(const json& j, Map& map, std::string& error)
{
	map.id = j.at("id").get<std::string>();
	map.name = j.value("name", map.id);
	map.spawn = posFromJson(j.at("spawn"));
	map.tilesets = j.value("tilesets", std::vector<std::string>{});
	map.metadata = j.value("metadata", json::object());
	if (map.id.empty()) {
		error = "map id is empty";
		return false;
	}
	return true;
}

bool readTile(const json& tj, Map& map, const ItemTypes& types, std::string& error)
{
	const Position p = posFromJson(tj);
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

json tileJson(const Tile& t);

// Chunk content kept as JSON while the chunk is not in memory. Tiles were validated when the file was read.
class JsonChunkSource final : public ChunkSource
{
public:
	explicit JsonChunkSource(const ItemTypes& types) : m_types(types) {}

	void addTile(ChunkKey chunk, const json& tileJson) { m_tilesByChunk[chunk].push_back(tileJson); }

	void loadChunk(ChunkKey chunk, Map& map) override
	{
		const auto found = m_tilesByChunk.find(chunk);
		if (found == m_tilesByChunk.end()) {
			return;
		}
		std::string error;
		for (const json& tileJson : found->second) {
			readTile(tileJson, map, m_types, error);
		}
	}
	void storeChunk(ChunkKey chunk, const std::vector<const Tile*>& tiles) override
	{
		json stored = json::array();
		for (const Tile* tile : tiles) {
			if (!tile->items().empty() || tile->flags != TILE_NONE) {
				stored.push_back(tileJson(*tile));
			}
		}
		if (stored.empty()) {
			m_tilesByChunk.erase(chunk);
		} else {
			m_tilesByChunk[chunk] = std::move(stored);
		}
	}
	bool hasChunk(ChunkKey chunk) const override { return m_tilesByChunk.contains(chunk); }
	std::vector<ChunkKey> chunkKeys() const override
	{
		std::vector<ChunkKey> keys;
		keys.reserve(m_tilesByChunk.size());
		for (const auto& [chunk, tiles] : m_tilesByChunk) {
			keys.push_back(chunk);
		}
		return keys;
	}

private:
	const ItemTypes& m_types;
	std::unordered_map<ChunkKey, json> m_tilesByChunk;
};

bool readMap(const json& j, Map& map, const ItemTypes& types, std::string& error)
{
	if (!checkMapFormat(j, error)) {
		return false;
	}
	map.clear();
	if (!readMapHeader(j, map, error)) {
		return false;
	}
	// Validate every tile once, then keep the content per chunk: chunks are built when first used.
	Map validationMap;
	auto source = std::make_unique<JsonChunkSource>(types);
	for (const auto& tj : j.at(key::TILES)) {
		if (!readTile(tj, validationMap, types, error)) {
			return false;
		}
		const Position position = posFromJson(tj);
		validationMap.removeTile(position);
		source->addTile(Map::chunkKeyOf(position), tj);
	}
	map.setChunkSource(std::move(source));
	for (const auto& chunkJson : j.value(key::PERMANENT_CHUNKS, json::array())) {
		map.setChunkPermanent(Map::chunkKey(chunkJson.at("x").get<int>(), chunkJson.at("y").get<int>()), true);
	}
	if (!Map::isValidPosition(map.spawn)) {
		error = "spawn out of range";
		return false;
	}
	return true;
}

} // namespace

bool loadMap(const std::filesystem::path& path, Map& map, const ItemTypes& types, std::string& error)
{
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

json mapHeaderJson(const Map& map)
{
	json j;
	j[key::FORMAT] = MAP_FORMAT_NAME;
	j[key::VERSION] = MAP_FORMAT_VERSION;
	j["id"] = map.id;
	j["name"] = map.name;
	j["spawn"] = posToJson(map.spawn);
	j["tilesets"] = map.tilesets;
	j["metadata"] = map.metadata;
	if (!map.permanentChunks().empty()) {
		json chunks = json::array();
		for (ChunkKey chunk : map.permanentChunks()) {
			chunks.push_back({{"x", Map::chunkX(chunk)}, {"y", Map::chunkY(chunk)}});
		}
		j[key::PERMANENT_CHUNKS] = chunks;
	}
	return j;
}

json tileJson(const Tile& t)
{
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

json tilesJson(const Map& map)
{
	json tiles = json::array();
	for (const Tile* t : map.sortedTiles()) {
		if (!t->items().empty() || t->flags != TILE_NONE) {
			tiles.push_back(tileJson(*t));
		}
	}
	return tiles;
}

// One tile per line: diff-friendly yet compact.
std::string formatMap(const json& header, const json& tiles)
{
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
bool writeFileAtomic(const std::filesystem::path& path, const std::string& text, std::string& error)
{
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

} // namespace

bool saveMap(const std::filesystem::path& path, const Map& map, std::string& error)
{
	map.loadAllChunks(); // chunks that are only in the source are saved too
	return writeFileAtomic(path, formatMap(mapHeaderJson(map), tilesJson(map)), error);
}

} // namespace g2d
