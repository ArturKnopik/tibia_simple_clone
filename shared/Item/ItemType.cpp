#include "Item/ItemType.h"

#include "Serialization/JsonManifest.h"

#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>

namespace g2d {

using json = nlohmann::json;

static const char* kKindNames[] = {"ground", "border", "bottom", "common", "top"};

const char* itemKindName(ItemKind kind) { return kKindNames[static_cast<int>(kind)]; }

bool parseItemKind(const std::string& text, ItemKind& out)
{
	for (int i = 0; i < ITEM_KIND_COUNT; ++i) {
		if (text == kKindNames[i]) {
			out = static_cast<ItemKind>(i);
			return true;
		}
	}
	return false;
}

uint32_t fnv1a(const void* data, size_t length, uint32_t hash)
{
	auto* bytes = static_cast<const uint8_t*>(data);
	for (size_t i = 0; i < length; ++i) {
		hash ^= bytes[i];
		hash *= 16777619u;
	}
	return hash;
}

namespace {

void readSprite(const json& itemJson, SpriteRef& sprite)
{
	sprite.sheet = itemJson.value("sheet", "");
	sprite.index = itemJson.value("sprite", 0);
	sprite.frames = std::max(1, itemJson.value("frames", 1));
	sprite.frameMilliseconds = std::max(16, itemJson.value("frameMs", 250));
	sprite.width = std::clamp(itemJson.value("width", 1), 1, 4);
	sprite.height = std::clamp(itemJson.value("height", 1), 1, 4);
}

bool parseItemType(const json& itemJson, uint16_t defaultMaxStack, ItemType& itemType, std::string& error)
{
	itemType.id = itemJson.at("id").get<uint16_t>();
	if (itemType.id == 0) {
		error = "item id 0 is reserved";
		return false;
	}
	itemType.name = itemJson.value("name", "");
	if (!parseItemKind(itemJson.value("kind", "common"), itemType.kind)) {
		error = "bad kind for item " + std::to_string(itemType.id);
		return false;
	}
	readSprite(itemJson, itemType.sprite);
	itemType.blocking = itemJson.value("blocking", false);
	itemType.movable = itemJson.value("movable", false);
	itemType.stackable = itemJson.value("stackable", false);
	itemType.maxStack = itemType.stackable
	                        ? uint16_t(std::clamp(itemJson.value("maxStack", int(defaultMaxStack)), 1, int(UINT16_MAX)))
	                        : uint16_t(1);
	itemType.elevation = itemJson.value("elevation", 0);
	itemType.description = itemJson.value("description", "");
	return true;
}

} // namespace

bool ItemTypes::load(const std::filesystem::path& mainFile, std::string& error)
{
	std::vector<JsonDocument> documents;
	if (!loadJsonManifest(mainFile, documents, error)) {
		return false;
	}
	m_typesById.clear();
	sheets.clear();
	files.clear();
	m_hash = 2166136261u;
	const JsonDocument* current = &documents.front();
	try {
		const json& main = documents.front().json;
		tileSize = main.value("tileSize", 32);
		defaultMaxStack =
		    uint16_t(std::clamp(main.value("defaultMaxStack", int(DEFAULT_MAX_STACK)), 1, int(UINT16_MAX)));
		for (const auto& [sheetName, sheetFile] : main.at("sheets").items()) {
			sheets[sheetName] = sheetFile.get<std::string>();
		}
		for (const auto& document : documents) {
			current = &document;
			if (!document.file.empty()) {
				files.push_back(document.file);
			}
			if (!loadDocument(document, error)) {
				return false;
			}
			m_hash = fnv1a(document.text.data(), document.text.size(), m_hash);
		}
	} catch (const std::exception& exception) {
		error = current->path.string() + ": " + exception.what();
		return false;
	}
	return true;
}

bool ItemTypes::loadDocument(const JsonDocument& document, std::string& error)
{
	for (const json* itemJson : jsonElements(document, "items")) {
		ItemType itemType;
		if (!parseItemType(*itemJson, defaultMaxStack, itemType, error)) {
			error = document.path.string() + ": " + error;
			return false;
		}
		if (!itemType.sprite.sheet.empty() && !sheets.count(itemType.sprite.sheet)) {
			error = document.path.string() + ": unknown sheet for item " + std::to_string(itemType.id);
			return false;
		}
		if (const ItemType* other = get(itemType.id)) {
			error = document.path.string() + ": duplicate item id " + std::to_string(itemType.id) + " (also in " +
			        (other->file.empty() ? "items.json" : other->file) + ")";
			return false;
		}
		itemType.file = document.file;
		add(itemType);
	}
	return true;
}

namespace {

nlohmann::ordered_json itemToJson(const ItemType& itemType, uint16_t defaultMaxStack)
{
	nlohmann::ordered_json itemJson = {{"id", itemType.id},
	                                   {"name", itemType.name},
	                                   {"kind", itemKindName(itemType.kind)},
	                                   {"sheet", itemType.sprite.sheet},
	                                   {"sprite", itemType.sprite.index}};
	if (itemType.sprite.frames > 1) {
		itemJson["frames"] = itemType.sprite.frames;
		itemJson["frameMs"] = itemType.sprite.frameMilliseconds;
	}
	if (itemType.sprite.width > 1) {
		itemJson["width"] = itemType.sprite.width;
	}
	if (itemType.sprite.height > 1) {
		itemJson["height"] = itemType.sprite.height;
	}
	if (itemType.blocking) {
		itemJson["blocking"] = true;
	}
	if (itemType.movable) {
		itemJson["movable"] = true;
	}
	if (itemType.stackable) {
		itemJson["stackable"] = true;
		if (itemType.maxStack != defaultMaxStack) {
			itemJson["maxStack"] = itemType.maxStack;
		}
	}
	if (itemType.elevation) {
		itemJson["elevation"] = itemType.elevation;
	}
	if (!itemType.description.empty()) {
		itemJson["description"] = itemType.description;
	}
	return itemJson;
}

} // namespace

bool ItemTypes::save(const std::filesystem::path& mainFile) const
{
	// group by file; files of new types (not listed yet) are appended to the list
	std::vector<std::string> order = files;
	std::map<std::string, nlohmann::ordered_json> byFile;
	for (const auto& file : files) {
		byFile[file] = nlohmann::ordered_json::array();
	}
	nlohmann::ordered_json inlineItems = nlohmann::ordered_json::array();
	for (const ItemType* itemType : all()) {
		if (itemType->file.empty()) {
			inlineItems.push_back(itemToJson(*itemType, defaultMaxStack));
			continue;
		}
		if (!byFile.count(itemType->file)) {
			order.push_back(itemType->file);
			byFile[itemType->file] = nlohmann::ordered_json::array();
		}
		byFile[itemType->file].push_back(itemToJson(*itemType, defaultMaxStack));
	}
	const auto directory = mainFile.parent_path();
	for (const auto& file : order) {
		if (!writeJsonFile(directory / file, nlohmann::ordered_json{{"items", byFile[file]}})) {
			return false;
		}
	}
	nlohmann::ordered_json main;
	main["version"] = 2;
	main["tileSize"] = tileSize;
	main["defaultMaxStack"] = defaultMaxStack;
	main["sheets"] = sheets;
	main["files"] = order;
	if (!inlineItems.empty()) {
		main["items"] = inlineItems;
	}
	return writeJsonFile(mainFile, main);
}

void ItemTypes::add(const ItemType& itemType)
{
	if (m_typesById.size() <= itemType.id) {
		m_typesById.resize(itemType.id + 1);
	}
	m_typesById[itemType.id] = itemType;
}

const ItemType* ItemTypes::findByName(const std::string& name) const
{
	const auto equalsIgnoreCase = [](const std::string& first, const std::string& second) {
		return first.size() == second.size() &&
		       std::equal(first.begin(), first.end(), second.begin(), [](char x, char y) {
			       return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
		       });
	};
	for (const ItemType& type : m_typesById) {
		if (type.id != 0 && equalsIgnoreCase(type.name, name)) {
			return &type;
		}
	}
	return nullptr;
}

uint16_t ItemTypes::nextFreeId() const
{
	for (uint16_t i = 1; i < m_typesById.size(); ++i) {
		if (m_typesById[i].id != i) {
			return i;
		}
	}
	return static_cast<uint16_t>(std::max<size_t>(1, m_typesById.size()));
}

std::vector<const ItemType*> ItemTypes::all() const
{
	std::vector<const ItemType*> result;
	for (auto& itemType : m_typesById) {
		if (itemType.id != 0) {
			result.push_back(&itemType);
		}
	}
	return result;
}

} // namespace g2d
