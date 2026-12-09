#include "Item/ItemType.h"

#include "Serialization/JsonManifest.h"

#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>

namespace g2d {

using json = nlohmann::json;

static const char* kKindNames[] = {"ground", "border", "bottom", "common", "top"};

const char* itemKindName(ItemKind k) { return kKindNames[static_cast<int>(k)]; }

bool parseItemKind(const std::string& s, ItemKind& out)
{
	for (int i = 0; i < ITEM_KIND_COUNT; ++i) {
		if (s == kKindNames[i]) {
			out = static_cast<ItemKind>(i);
			return true;
		}
	}
	return false;
}

uint32_t fnv1a(const void* data, size_t len, uint32_t h)
{
	auto* p = static_cast<const uint8_t*>(data);
	for (size_t i = 0; i < len; ++i) {
		h ^= p[i];
		h *= 16777619u;
	}
	return h;
}

namespace {

void readSprite(const json& it, SpriteRef& sprite)
{
	sprite.sheet = it.value("sheet", "");
	sprite.index = it.value("sprite", 0);
	sprite.frames = std::max(1, it.value("frames", 1));
	sprite.frameMs = std::max(16, it.value("frameMs", 250));
	sprite.width = std::clamp(it.value("width", 1), 1, 4);
	sprite.height = std::clamp(it.value("height", 1), 1, 4);
}

bool parseItemType(const json& it, uint16_t defaultMaxStack, ItemType& t, std::string& error)
{
	t.id = it.at("id").get<uint16_t>();
	if (t.id == 0) {
		error = "item id 0 is reserved";
		return false;
	}
	t.name = it.value("name", "");
	if (!parseItemKind(it.value("kind", "common"), t.kind)) {
		error = "bad kind for item " + std::to_string(t.id);
		return false;
	}
	readSprite(it, t.sprite);
	t.blocking = it.value("blocking", false);
	t.movable = it.value("movable", false);
	t.stackable = it.value("stackable", false);
	t.maxStack = t.stackable ? uint16_t(std::clamp(it.value("maxStack", int(defaultMaxStack)), 1, int(UINT16_MAX)))
	                         : uint16_t(1);
	t.elevation = it.value("elevation", 0);
	t.description = it.value("description", "");
	return true;
}

} // namespace

bool ItemTypes::load(const std::filesystem::path& mainFile, std::string& error)
{
	std::vector<JsonDocument> docs;
	if (!loadJsonManifest(mainFile, docs, error)) {
		return false;
	}
	m_typesById.clear();
	sheets.clear();
	files.clear();
	m_hash = 2166136261u;
	const JsonDocument* current = &docs.front();
	try {
		const json& main = docs.front().json;
		tileSize = main.value("tileSize", 32);
		defaultMaxStack =
		    uint16_t(std::clamp(main.value("defaultMaxStack", int(DEFAULT_MAX_STACK)), 1, int(UINT16_MAX)));
		for (const auto& [k, v] : main.at("sheets").items()) {
			sheets[k] = v.get<std::string>();
		}
		for (const auto& doc : docs) {
			current = &doc;
			if (!doc.file.empty()) {
				files.push_back(doc.file);
			}
			if (!loadDocument(doc, error)) {
				return false;
			}
			m_hash = fnv1a(doc.text.data(), doc.text.size(), m_hash);
		}
	} catch (const std::exception& e) {
		error = current->path.string() + ": " + e.what();
		return false;
	}
	return true;
}

bool ItemTypes::loadDocument(const JsonDocument& doc, std::string& error)
{
	for (const json* it : jsonElements(doc, "items")) {
		ItemType t;
		if (!parseItemType(*it, defaultMaxStack, t, error)) {
			error = doc.path.string() + ": " + error;
			return false;
		}
		if (!t.sprite.sheet.empty() && !sheets.count(t.sprite.sheet)) {
			error = doc.path.string() + ": unknown sheet for item " + std::to_string(t.id);
			return false;
		}
		if (const ItemType* other = get(t.id)) {
			error = doc.path.string() + ": duplicate item id " + std::to_string(t.id) + " (also in " +
			        (other->file.empty() ? "items.json" : other->file) + ")";
			return false;
		}
		t.file = doc.file;
		add(t);
	}
	return true;
}

namespace {

nlohmann::ordered_json itemToJson(const ItemType& t, uint16_t defaultMaxStack)
{
	nlohmann::ordered_json it = {{"id", t.id},
	                             {"name", t.name},
	                             {"kind", itemKindName(t.kind)},
	                             {"sheet", t.sprite.sheet},
	                             {"sprite", t.sprite.index}};
	if (t.sprite.frames > 1) {
		it["frames"] = t.sprite.frames;
		it["frameMs"] = t.sprite.frameMs;
	}
	if (t.sprite.width > 1) {
		it["width"] = t.sprite.width;
	}
	if (t.sprite.height > 1) {
		it["height"] = t.sprite.height;
	}
	if (t.blocking) {
		it["blocking"] = true;
	}
	if (t.movable) {
		it["movable"] = true;
	}
	if (t.stackable) {
		it["stackable"] = true;
		if (t.maxStack != defaultMaxStack) {
			it["maxStack"] = t.maxStack;
		}
	}
	if (t.elevation) {
		it["elevation"] = t.elevation;
	}
	if (!t.description.empty()) {
		it["description"] = t.description;
	}
	return it;
}

} // namespace

bool ItemTypes::save(const std::filesystem::path& mainFile) const
{
	// group by file; files of new types (not listed yet) are appended to the list
	std::vector<std::string> order = files;
	std::map<std::string, nlohmann::ordered_json> byFile;
	for (const auto& f : files) {
		byFile[f] = nlohmann::ordered_json::array();
	}
	nlohmann::ordered_json inlineItems = nlohmann::ordered_json::array();
	for (const ItemType* t : all()) {
		if (t->file.empty()) {
			inlineItems.push_back(itemToJson(*t, defaultMaxStack));
			continue;
		}
		if (!byFile.count(t->file)) {
			order.push_back(t->file);
			byFile[t->file] = nlohmann::ordered_json::array();
		}
		byFile[t->file].push_back(itemToJson(*t, defaultMaxStack));
	}
	const auto dir = mainFile.parent_path();
	for (const auto& f : order) {
		if (!writeJsonFile(dir / f, nlohmann::ordered_json{{"items", byFile[f]}})) {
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

void ItemTypes::add(const ItemType& t)
{
	if (m_typesById.size() <= t.id) {
		m_typesById.resize(t.id + 1);
	}
	m_typesById[t.id] = t;
}

const ItemType* ItemTypes::findByName(const std::string& name) const
{
	const auto equalsIgnoreCase = [](const std::string& a, const std::string& b) {
		return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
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
	std::vector<const ItemType*> r;
	for (auto& t : m_typesById) {
		if (t.id != 0) {
			r.push_back(&t);
		}
	}
	return r;
}

} // namespace g2d
