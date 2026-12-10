#include "Serialization/MapIO.h"

#include <fstream>
#include <sstream>
#include <unordered_map>

namespace g2d {

using json = nlohmann::json;

static json positionToJson(const Position& position)
{
	return {{"x", position.x}, {"y", position.y}, {"z", position.z}};
}
static Position positionFromJson(const json& positionJson)
{
	const int x = positionJson.at("x").get<int>(), y = positionJson.at("y").get<int>(),
	          z = positionJson.at("z").get<int>();
	if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
		throw std::runtime_error("position out of range");
	}
	return {static_cast<uint16_t>(x), static_cast<uint16_t>(y), static_cast<uint8_t>(z)};
}

json itemToJson(const Item& item)
{
	if (item.count == 1 && !item.actionId && !item.transition && item.properties.empty()) {
		return item.typeId;
	}
	json itemJson = {{"id", item.typeId}};
	if (item.count != 1) {
		itemJson["count"] = item.count;
	}
	if (item.actionId) {
		itemJson["actionId"] = item.actionId;
	}
	if (item.transition) {
		json transitionJson = positionToJson(item.transition->destination);
		transitionJson["type"] = transitionTypeName(item.transition->type);
		itemJson["transition"] = transitionJson;
	}
	if (!item.properties.empty()) {
		json propertiesJson = json::object();
		for (auto& [key, value] : item.properties) {
			propertiesJson[key] = value;
		}
		itemJson["props"] = propertiesJson;
	}
	return itemJson;
}

bool itemFromJson(const json& itemJson, Item& item, std::string& error)
{
	try {
		item = Item();
		if (itemJson.is_number_unsigned()) {
			item.typeId = itemJson.get<uint16_t>();
			return true;
		}
		item.typeId = itemJson.at("id").get<uint16_t>();
		item.count = static_cast<uint16_t>(std::clamp(itemJson.value("count", 1), 1, int(UINT16_MAX)));
		item.actionId = itemJson.value("actionId", uint16_t(0));
		if (itemJson.contains("transition")) {
			const json& transitionJson = itemJson["transition"];
			Transition transition;
			if (!parseTransitionType(transitionJson.at("type").get<std::string>(), transition.type)) {
				error = "bad transition type";
				return false;
			}
			transition.destination = positionFromJson(transitionJson);
			item.transition = transition;
		}
		if (itemJson.contains("props")) {
			for (auto& [key, value] : itemJson["props"].items()) {
				item.properties.emplace_back(key, value.is_string() ? value.get<std::string>() : value.dump());
			}
		}
		return true;
	} catch (const std::exception& exception) {
		error = exception.what();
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

bool checkMapFormat(const json& mapJson, std::string& error)
{
	if (mapJson.value(key::FORMAT, "") != MAP_FORMAT_NAME) {
		error = "not a game2d map";
		return false;
	}
	const int version = mapJson.value(key::VERSION, 0);
	if (version < 1 || version > MAP_FORMAT_VERSION) {
		error = "unsupported map version " + std::to_string(version);
		return false;
	}
	return true;
}

// Legacy files carry "width"/"height": the world is unbounded now, so they are ignored on read.
bool readMapHeader(const json& mapJson, Map& map, std::string& error)
{
	map.id = mapJson.at("id").get<std::string>();
	map.name = mapJson.value("name", map.id);
	map.spawn = positionFromJson(mapJson.at("spawn"));
	map.tilesets = mapJson.value("tilesets", std::vector<std::string>{});
	map.metadata = mapJson.value("metadata", json::object());
	if (map.id.empty()) {
		error = "map id is empty";
		return false;
	}
	return true;
}

bool readTile(const json& tileJson, Map& map, const ItemTypes& types, std::string& error)
{
	const Position position = positionFromJson(tileJson);
	Tile& tile = map.getOrCreateTile(position);
	tile.flags = tileJson.value("flags", uint8_t(0));
	for (const auto& itemJson : tileJson.value("items", json::array())) {
		Item item;
		if (!itemFromJson(itemJson, item, error)) {
			error = "tile " + position.str() + ": " + error;
			return false;
		}
		if (!types.get(item.typeId)) {
			error = "tile " + position.str() + ": unknown item id " + std::to_string(item.typeId);
			return false;
		}
		tile.addItem(item, types);
	}
	return true;
}

json tileJson(const Tile& tile);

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

bool readMap(const json& mapJson, Map& map, const ItemTypes& types, std::string& error)
{
	if (!checkMapFormat(mapJson, error)) {
		return false;
	}
	map.clear();
	if (!readMapHeader(mapJson, map, error)) {
		return false;
	}
	// Validate every tile once, then keep the content per chunk: chunks are built when first used.
	Map validationMap;
	auto source = std::make_unique<JsonChunkSource>(types);
	for (const auto& tileJson : mapJson.at(key::TILES)) {
		if (!readTile(tileJson, validationMap, types, error)) {
			return false;
		}
		const Position position = positionFromJson(tileJson);
		validationMap.removeTile(position);
		source->addTile(Map::chunkKeyOf(position), tileJson);
	}
	map.setChunkSource(std::move(source));
	for (const auto& chunkJson : mapJson.value(key::PERMANENT_CHUNKS, json::array())) {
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
	const json mapJson = json::parse(in, nullptr, false);
	if (mapJson.is_discarded()) {
		error = "invalid JSON in " + path.string();
		return false;
	}
	try {
		return readMap(mapJson, map, types, error);
	} catch (const std::exception& exception) {
		error = std::string("map ") + path.string() + ": " + exception.what();
		return false;
	}
}

namespace {

json mapHeaderJson(const Map& map)
{
	json mapJson;
	mapJson[key::FORMAT] = MAP_FORMAT_NAME;
	mapJson[key::VERSION] = MAP_FORMAT_VERSION;
	mapJson["id"] = map.id;
	mapJson["name"] = map.name;
	mapJson["spawn"] = positionToJson(map.spawn);
	mapJson["tilesets"] = map.tilesets;
	mapJson["metadata"] = map.metadata;
	if (!map.permanentChunks().empty()) {
		json chunks = json::array();
		for (ChunkKey chunk : map.permanentChunks()) {
			chunks.push_back({{"x", Map::chunkX(chunk)}, {"y", Map::chunkY(chunk)}});
		}
		mapJson[key::PERMANENT_CHUNKS] = chunks;
	}
	return mapJson;
}

json tileJson(const Tile& tile)
{
	json tileJsonObject = positionToJson(tile.position());
	if (tile.flags) {
		tileJsonObject["flags"] = tile.flags;
	}
	json items = json::array();
	for (const auto& item : tile.items()) {
		items.push_back(itemToJson(item));
	}
	tileJsonObject["items"] = items;
	return tileJsonObject;
}

json tilesJson(const Map& map)
{
	json tiles = json::array();
	for (const Tile* tile : map.sortedTiles()) {
		if (!tile->items().empty() || tile->flags != TILE_NONE) {
			tiles.push_back(tileJson(*tile));
		}
	}
	return tiles;
}

// One tile per line: diff-friendly yet compact.
std::string formatMap(const json& header, const json& tiles)
{
	std::ostringstream stream;
	stream << "{\n";
	bool first = true;
	for (const auto& [key, value] : header.items()) {
		stream << (first ? "" : ",\n") << " " << json(key).dump() << ": " << value.dump();
		first = false;
	}
	stream << ",\n \"tiles\": [\n";
	for (size_t i = 0; i < tiles.size(); ++i) {
		stream << "  " << tiles[i].dump() << (i + 1 < tiles.size() ? ",\n" : "\n");
	}
	stream << " ]\n}\n";
	return stream.str();
}

// Writes to <path>.tmp first and renames, so a failed write never destroys the old file.
bool writeFileAtomic(const std::filesystem::path& path, const std::string& text, std::string& error)
{
	std::filesystem::path temporaryPath = path;
	temporaryPath += ".tmp";
	{
		std::ofstream out(temporaryPath, std::ios::binary);
		if (!out) {
			error = "cannot write " + temporaryPath.string();
			return false;
		}
		out << text;
		if (!out) {
			error = "write failed";
			return false;
		}
	}
	std::error_code errorCode;
	std::filesystem::rename(temporaryPath, path, errorCode);
	if (errorCode) {
		error = errorCode.message();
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
