#include "Assets/Assets.h"

#include "Serialization/JsonManifest.h"

#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>
#include <stdexcept>

namespace g2d {

using json = nlohmann::json;
using ordered_json = nlohmann::ordered_json;

namespace {

constexpr int SECTION_ORDER_SETTINGS = 0;
constexpr int SECTION_ORDER_SHEETS = 10;
constexpr int SECTION_ORDER_TYPES = 50;
constexpr const char* NEW_ITEMS_FILE = "items/new.json";
constexpr const char* NEW_SHEETS_FILE = "assets/sheets.json";

[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

// Rejects keys a definition does not know, so a typo ("decay_to") does not silently fall back to a default.
void requireKnownKeys(const json& object, std::initializer_list<const char*> knownKeys, const std::string& what)
{
	for (const auto& [key, value] : object.items()) {
		if (std::none_of(knownKeys.begin(), knownKeys.end(), [&](const char* known) { return key == known; })) {
			fail(what + ": unknown field \"" + key + "\"");
		}
	}
}

const json& requireArray(const json& section, const char* what)
{
	if (!section.is_array()) {
		fail(std::string("\"") + what + "\" must be an array");
	}
	return section;
}

void requireObject(const json& value, const std::string& what)
{
	if (!value.is_object()) {
		fail(what + " must be an object");
	}
}

int intInRange(const json& object, const char* key, int fallback, int minimum, int maximum, const std::string& what)
{
	if (!object.contains(key)) {
		return fallback;
	}
	const json& value = object.at(key);
	if (!value.is_number_integer()) {
		fail(what + ": \"" + key + "\" must be an integer");
	}
	const int64_t number = value.get<int64_t>();
	if (number < minimum || number > maximum) {
		fail(what + ": \"" + key + "\" must be " + std::to_string(minimum) + ".." + std::to_string(maximum));
	}
	return int(number);
}

std::string stringField(const json& object, const char* key, const std::string& what, bool required)
{
	if (!object.contains(key)) {
		if (required) {
			fail(what + ": \"" + key + "\" is missing");
		}
		return {};
	}
	if (!object.at(key).is_string()) {
		fail(what + ": \"" + key + "\" must be a string");
	}
	return object.at(key).get<std::string>();
}

bool boolField(const json& object, const char* key, bool fallback, const std::string& what)
{
	if (!object.contains(key)) {
		return fallback;
	}
	if (!object.at(key).is_boolean()) {
		fail(what + ": \"" + key + "\" must be true or false");
	}
	return object.at(key).get<bool>();
}

std::string describe(const char* type, uint32_t id, const std::string& name)
{
	return std::string(type) + " " + std::to_string(id) + (name.empty() ? "" : " '" + name + "'");
}

template <class T>
void requireUnique(const std::vector<T>& list, const T& entry, const char* type)
{
	for (const T& other : list) {
		if (other.id == entry.id) {
			fail("duplicate " + std::string(type) + " id " + std::to_string(entry.id) + " (also in " + other.file +
			     ")");
		}
		if (other.name == entry.name) {
			fail("duplicate " + std::string(type) + " name '" + entry.name + "' (also in " + other.file + ")");
		}
	}
}

void validateSprite(const SpriteDefinition& sprite, const Assets& assets, const std::string& what)
{
	if (sprite.sheet.empty()) {
		fail(what + ": the sprite has no sheet");
	}
	if (!assets.sheets.contains(sprite.sheet)) {
		fail(what + ": unknown sheet '" + sprite.sheet + "'");
	}
	const int largest = MAX_SPRITE_TILES * assets.settings.tileSize;
	if (sprite.width < 1 || sprite.height < 1 || sprite.width > largest || sprite.height > largest) {
		fail(what + ": sprite size must be 1.." + std::to_string(largest) + " pixels");
	}
	if (sprite.frames.empty()) {
		fail(what + ": the sprite has no frames");
	}
}

ordered_json itemToJson(const ItemType& itemType, uint16_t defaultMaxStack)
{
	ordered_json itemJson = {{"id", itemType.id},
	                         {"name", itemType.name},
	                         {"kind", itemKindName(itemType.kind)},
	                         {"sprite", spriteToJson(itemType.sprite)}};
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
	if (itemType.decays()) {
		itemJson["decayTime"] = itemType.decayTime;
		itemJson["decayTo"] = itemType.decayTo;
	}
	return itemJson;
}

// Existing content of an asset file (key order kept), or an empty object.
ordered_json readOrderedJson(const std::filesystem::path& path)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		return ordered_json::object();
	}
	std::stringstream text;
	text << in.rdbuf();
	ordered_json content = ordered_json::parse(text.str(), nullptr, false);
	return content.is_object() ? content : ordered_json::object();
}

} // namespace

nlohmann::ordered_json spriteToJson(const SpriteDefinition& sprite)
{
	ordered_json spriteJson;
	spriteJson["sheet"] = sprite.sheet;
	if (sprite.width == sprite.height) {
		spriteJson["size"] = sprite.width;
	} else {
		spriteJson["size"] = {sprite.width, sprite.height};
	}
	if (sprite.frames.size() == 1) {
		spriteJson["x"] = sprite.frames.front().x;
		spriteJson["y"] = sprite.frames.front().y;
		return spriteJson;
	}
	ordered_json frames = ordered_json::array();
	for (const SpriteFrame& frame : sprite.frames) {
		frames.push_back({{"x", frame.x}, {"y", frame.y}});
	}
	spriteJson["frames"] = std::move(frames);
	spriteJson["frameMs"] = sprite.frameMilliseconds;
	if (!sprite.isSynchronised) {
		spriteJson["isSynchronised"] = false;
	}
	return spriteJson;
}

int OutfitType::width() const
{
	int largest = 1;
	for (const SpriteDefinition& sprite : directions) {
		largest = std::max(largest, sprite.width);
	}
	return largest;
}

int OutfitType::height() const
{
	int largest = 1;
	for (const SpriteDefinition& sprite : directions) {
		largest = std::max(largest, sprite.height);
	}
	return largest;
}

// ------------------------------------------------------------------ sections

Assets::Assets() { registerBuiltInSections(); }

void Assets::registerSection(Section section)
{
	if (section.key.empty() || !section.parse) {
		throw std::invalid_argument("asset section needs a key and a parser");
	}
	const std::string key = section.key;
	m_sections[key] = std::move(section);
}

void Assets::registerBuiltInSections()
{
	registerSection({"settings", SECTION_ORDER_SETTINGS,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseSettings(section, source.file);
	                 },
	                 {}});
	registerSection({"sheets", SECTION_ORDER_SHEETS,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseSheets(section, source.file);
	                 },
	                 {}});
	registerSection({"items", SECTION_ORDER_TYPES,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseItems(section, source.file);
	                 },
	                 {}});
	registerSection({"outfits", SECTION_ORDER_TYPES,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseOutfits(section, source.file);
	                 },
	                 {}});
	registerSection({"effects", SECTION_ORDER_TYPES,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseAnimations(section, source.file, source.assets.m_effects, "effect");
	                 },
	                 {}});
	registerSection({"missiles", SECTION_ORDER_TYPES,
	                 [](const json& section, const SectionSource& source) {
		                 source.assets.parseAnimations(section, source.file, source.assets.m_missiles, "missile");
	                 },
	                 {}});
}

void Assets::clear()
{
	items.clear();
	settings = {};
	sheets.clear();
	sheetFiles.clear();
	m_outfits.clear();
	m_effects.clear();
	m_missiles.clear();
	m_animationGroups.clear();
	m_files.clear();
	m_settingFiles.clear();
	m_hash = 0;
	for (auto& [key, section] : m_sections) {
		if (section.clear) {
			section.clear();
		}
	}
}

// ------------------------------------------------------------------ loading

bool Assets::load(const std::filesystem::path& manifestFile, std::string& error)
{
	clear();
	std::vector<JsonDocument> documents;
	if (!loadJsonManifest(manifestFile, documents, error)) {
		return false;
	}
	const JsonDocument& manifest = documents.front();
	for (const auto& [key, value] : manifest.json.items()) {
		if (key != "version" && key != "files") {
			error = manifestFile.string() + ": the manifest only lists files; move \"" + key +
			        "\" into one of the listed files";
			return false;
		}
	}
	if (manifest.json.value("version", 0) != ASSET_FORMAT_VERSION) {
		error = manifestFile.string() + ": unsupported asset format version (expected " +
		        std::to_string(ASSET_FORMAT_VERSION) + ")";
		return false;
	}

	// Every section of every file, in section order; inside one order in file order (manifest order).
	struct PendingSection
	{
		const Section* section;
		const JsonDocument* document;
		const json* content;
	};
	std::vector<PendingSection> pending;
	for (size_t index = 1; index < documents.size(); ++index) {
		const JsonDocument& document = documents[index];
		m_files.push_back(document.file);
		for (const auto& [key, value] : document.json.items()) {
			const auto found = m_sections.find(key);
			if (found == m_sections.end()) {
				error = document.path.string() + ": unknown asset type \"" + key + "\"";
				clear();
				return false;
			}
			pending.push_back({&found->second, &document, &value});
		}
	}
	std::stable_sort(pending.begin(), pending.end(), [](const PendingSection& first, const PendingSection& second) {
		return first.section->order < second.section->order;
	});
	for (const PendingSection& entry : pending) {
		try {
			entry.section->parse(*entry.content, SectionSource{entry.document->file, *this});
		} catch (const std::exception& exception) {
			error = entry.document->path.string() + ": \"" + entry.section->key + "\": " + exception.what();
			clear();
			return false;
		}
	}
	try {
		validate();
	} catch (const std::exception& exception) {
		error = exception.what();
		clear();
		return false;
	}
	rebuildAnimationGroups();
	m_hash = 2166136261u;
	for (const JsonDocument& document : documents) {
		m_hash = fnv1a(document.text.data(), document.text.size(), m_hash);
	}
	return true;
}

void Assets::parseSettings(const json& section, const std::string& file)
{
	requireObject(section, "\"settings\"");
	requireKnownKeys(section, {"tileSize", "defaultMaxStack", "missileMsPerTile"}, "settings");
	for (const auto& [key, value] : section.items()) {
		if (const auto [entry, inserted] = m_settingFiles.emplace(key, file); !inserted) {
			fail("\"" + key + "\" is already set in " + entry->second);
		}
	}
	settings.tileSize = intInRange(section, "tileSize", settings.tileSize, 8, 256, "settings");
	settings.defaultMaxStack =
	    uint16_t(intInRange(section, "defaultMaxStack", settings.defaultMaxStack, 1, UINT16_MAX, "settings"));
	settings.missileMillisecondsPerTile =
	    intInRange(section, "missileMsPerTile", settings.missileMillisecondsPerTile, 1, 1000, "settings");
}

void Assets::parseSheets(const json& section, const std::string& file)
{
	requireObject(section, "\"sheets\"");
	for (const auto& [name, path] : section.items()) {
		if (!path.is_string() || path.get<std::string>().empty()) {
			fail("sheet '" + name + "': the value must be an image path");
		}
		if (sheets.contains(name)) {
			fail("duplicate sheet '" + name + "' (also in " + sheetFiles.at(name) + ")");
		}
		sheets[name] = path.get<std::string>();
		sheetFiles[name] = file;
	}
}

SpriteDefinition Assets::defaultSprite() const
{
	SpriteDefinition sprite;
	sprite.width = sprite.height = settings.tileSize;
	return sprite;
}

SpriteDefinition Assets::parseSprite(const json& spriteJson, const SpriteDefinition& defaults) const
{
	requireObject(spriteJson, "sprite");
	requireKnownKeys(spriteJson, {"sheet", "size", "x", "y", "frames", "frameMs", "isSynchronised"}, "sprite");
	SpriteDefinition sprite = defaults;
	sprite.animationGroup = NO_ANIMATION_GROUP;
	if (spriteJson.contains("sheet")) {
		sprite.sheet = stringField(spriteJson, "sheet", "sprite", true);
	}
	if (spriteJson.contains("size")) {
		const json& size = spriteJson.at("size");
		if (size.is_number_integer()) {
			sprite.width = sprite.height = size.get<int>();
		} else if (size.is_array() && size.size() == 2 && size[0].is_number_integer() && size[1].is_number_integer()) {
			sprite.width = size[0].get<int>();
			sprite.height = size[1].get<int>();
		} else {
			fail("sprite: \"size\" must be a number of pixels or [width, height]");
		}
	}
	const int x = intInRange(spriteJson, "x", 0, 0, 1 << 16, "sprite");
	const int y = intInRange(spriteJson, "y", 0, 0, 1 << 16, "sprite");
	if (spriteJson.contains("frames")) {
		const json& frames = spriteJson.at("frames");
		if (frames.is_array()) {
			// explicit rectangles: the exact layout of the animation in the sheet
			if (spriteJson.contains("x") || spriteJson.contains("y")) {
				fail("sprite: give either \"x\"/\"y\" or a list of \"frames\"");
			}
			if (frames.empty() || frames.size() > size_t(MAX_SPRITE_FRAMES)) {
				fail("sprite: \"frames\" must list 1.." + std::to_string(MAX_SPRITE_FRAMES) + " frames");
			}
			sprite.frames.clear();
			for (const json& frame : frames) {
				requireObject(frame, "sprite frame");
				requireKnownKeys(frame, {"x", "y"}, "sprite frame");
				if (!frame.contains("x") || !frame.contains("y")) {
					fail("sprite frame: needs \"x\" and \"y\"");
				}
				sprite.frames.push_back({intInRange(frame, "x", 0, 0, 1 << 16, "sprite frame"),
				                         intInRange(frame, "y", 0, 0, 1 << 16, "sprite frame")});
			}
		} else if (frames.is_number_integer()) {
			// shorthand: `frames` rectangles in a row, the first one at x, y
			const int frameCount = intInRange(spriteJson, "frames", 1, 1, MAX_SPRITE_FRAMES, "sprite");
			sprite.frames.clear();
			for (int frame = 0; frame < frameCount; ++frame) {
				sprite.frames.push_back({x + frame * sprite.width, y});
			}
		} else {
			fail("sprite: \"frames\" must be a list of {\"x\", \"y\"} or a frame count");
		}
	} else if (spriteJson.contains("x") || spriteJson.contains("y")) {
		sprite.frames = {SpriteFrame{x, y}};
	}
	sprite.frameMilliseconds =
	    intInRange(spriteJson, "frameMs", sprite.frameMilliseconds, MIN_FRAME_MILLISECONDS, 600000, "sprite");
	sprite.isSynchronised = boolField(spriteJson, "isSynchronised", sprite.isSynchronised, "sprite");
	return sprite;
}

void Assets::parseItems(const json& section, const std::string& file)
{
	for (const json& itemJson : requireArray(section, "items")) {
		requireObject(itemJson, "item");
		ItemType itemType;
		const int id = intInRange(itemJson, "id", -1, 0, UINT16_MAX, "item");
		if (id < 0) {
			fail("item without \"id\"");
		}
		if (id == NO_ITEM) {
			fail("item id 0 is reserved");
		}
		itemType.id = uint16_t(id);
		itemType.name = stringField(itemJson, "name", "item " + std::to_string(id), false);
		const std::string what = describe("item", itemType.id, itemType.name);
		requireKnownKeys(itemJson,
		                 {"id", "name", "kind", "sprite", "blocking", "movable", "stackable", "maxStack", "elevation",
		                  "description", "decayTime", "decayTo"},
		                 what);
		if (!parseItemKind(itemJson.contains("kind") ? stringField(itemJson, "kind", what, true) : "common",
		                   itemType.kind)) {
			fail(what + ": unknown kind");
		}
		if (!itemJson.contains("sprite")) {
			fail(what + ": \"sprite\" is missing");
		}
		try {
			itemType.sprite = parseSprite(itemJson.at("sprite"), defaultSprite());
		} catch (const std::exception& exception) {
			fail(what + ": " + exception.what());
		}
		itemType.blocking = boolField(itemJson, "blocking", false, what);
		itemType.movable = boolField(itemJson, "movable", false, what);
		itemType.stackable = boolField(itemJson, "stackable", false, what);
		itemType.maxStack = itemType.stackable ? uint16_t(intInRange(itemJson, "maxStack", settings.defaultMaxStack,
		                                                             1, UINT16_MAX, what))
		                                       : uint16_t(1);
		itemType.elevation = intInRange(itemJson, "elevation", 0, 0, 64, what);
		itemType.description = stringField(itemJson, "description", what, false);
		itemType.decayTime = uint32_t(intInRange(itemJson, "decayTime", 0, 0, INT32_MAX, what));
		itemType.decayTo = uint16_t(intInRange(itemJson, "decayTo", NO_ITEM, 0, UINT16_MAX, what));
		if (itemJson.contains("decayTo") && !itemType.decays()) {
			fail(what + ": \"decayTo\" needs a \"decayTime\" above 0");
		}
		if (const ItemType* other = items.get(itemType.id)) {
			fail("duplicate item id " + std::to_string(itemType.id) + " (also in " + other->file + ")");
		}
		itemType.file = file;
		items.add(itemType);
	}
}

void Assets::parseOutfits(const json& section, const std::string& file)
{
	static const char* const DIRECTION_NAMES[OUTFIT_DIRECTION_COUNT] = {"north", "east", "south", "west"};
	for (const json& outfitJson : requireArray(section, "outfits")) {
		requireObject(outfitJson, "outfit");
		OutfitType outfit;
		outfit.id = uint16_t(intInRange(outfitJson, "id", -1, 0, UINT16_MAX, "outfit"));
		if (!outfitJson.contains("id")) {
			fail("outfit without \"id\"");
		}
		outfit.name = stringField(outfitJson, "name", "outfit " + std::to_string(outfit.id), true);
		const std::string what = describe("outfit", outfit.id, outfit.name);
		requireKnownKeys(outfitJson, {"id", "name", "sheet", "size", "directions"}, what);
		// sheet and size given once for the outfit apply to every direction
		json shared = json::object();
		for (const char* key : {"sheet", "size"}) {
			if (outfitJson.contains(key)) {
				shared[key] = outfitJson.at(key);
			}
		}
		if (!outfitJson.contains("directions")) {
			fail(what + ": \"directions\" is missing");
		}
		const json& directions = outfitJson.at("directions");
		requireObject(directions, what + ": \"directions\"");
		requireKnownKeys(directions, {"north", "east", "south", "west"}, what + ": \"directions\"");
		try {
			const SpriteDefinition defaults = parseSprite(shared, defaultSprite());
			for (int direction = 0; direction < OUTFIT_DIRECTION_COUNT; ++direction) {
				if (!directions.contains(DIRECTION_NAMES[direction])) {
					fail(std::string("direction \"") + DIRECTION_NAMES[direction] + "\" is missing");
				}
				outfit.directions[size_t(direction)] = parseSprite(directions.at(DIRECTION_NAMES[direction]), defaults);
			}
		} catch (const std::exception& exception) {
			fail(what + ": " + exception.what());
		}
		requireUnique(m_outfits, outfit, "outfit");
		outfit.file = file;
		m_outfits.push_back(std::move(outfit));
	}
}

void Assets::parseAnimations(const json& section, const std::string& file, std::vector<AnimationType>& list,
                             const char* what)
{
	for (const json& animationJson : requireArray(section, what)) {
		requireObject(animationJson, what);
		AnimationType animation;
		if (!animationJson.contains("id")) {
			fail(std::string(what) + " without \"id\"");
		}
		animation.id = uint16_t(intInRange(animationJson, "id", 0, 0, 0xFF, what)); // one byte on the wire
		animation.name = stringField(animationJson, "name", describe(what, animation.id, ""), true);
		const std::string description = describe(what, animation.id, animation.name);
		requireKnownKeys(animationJson, {"id", "name", "sprite"}, description);
		if (!animationJson.contains("sprite")) {
			fail(description + ": \"sprite\" is missing");
		}
		try {
			animation.sprite = parseSprite(animationJson.at("sprite"), defaultSprite());
		} catch (const std::exception& exception) {
			fail(description + ": " + exception.what());
		}
		requireUnique(list, animation, what);
		animation.file = file;
		list.push_back(std::move(animation));
	}
}

// Cross-references, checked once every file is read (a sheet or a decay target may be defined in a later file).
void Assets::validate() const
{
	for (const ItemType* itemType : items.all()) {
		const std::string what = itemType->file + ": " + describe("item", itemType->id, itemType->name);
		validateSprite(itemType->sprite, *this, what);
		if (!itemType->decays()) {
			continue;
		}
		if (itemType->stackable) {
			fail(what + ": stackable items cannot decay");
		}
		if (itemType->decayTo != NO_ITEM && !items.get(itemType->decayTo)) {
			fail(what + ": \"decayTo\" names unknown item " + std::to_string(itemType->decayTo));
		}
	}
	for (const OutfitType& outfit : m_outfits) {
		for (const SpriteDefinition& sprite : outfit.directions) {
			validateSprite(sprite, *this, outfit.file + ": " + describe("outfit", outfit.id, outfit.name));
		}
	}
	for (const AnimationType& effect : m_effects) {
		validateSprite(effect.sprite, *this, effect.file + ": " + describe("effect", effect.id, effect.name));
	}
	for (const AnimationType& missile : m_missiles) {
		validateSprite(missile.sprite, *this, missile.file + ": " + describe("missile", missile.id, missile.name));
	}
}

void Assets::rebuildAnimationGroups()
{
	m_animationGroups.clear();
	std::map<std::pair<int, int>, uint16_t> groupByTiming;
	const auto assign = [&](SpriteDefinition& sprite) {
		sprite.animationGroup = NO_ANIMATION_GROUP;
		if (!sprite.isAnimated()) {
			return;
		}
		const auto key = std::make_pair(sprite.frameCount(), sprite.frameMilliseconds);
		auto [entry, inserted] = groupByTiming.emplace(key, uint16_t(m_animationGroups.size()));
		if (inserted) {
			m_animationGroups.push_back({sprite.frameCount(), sprite.frameMilliseconds});
		}
		sprite.animationGroup = entry->second;
	};
	for (ItemType* itemType : items.allMutable()) {
		assign(itemType->sprite);
	}
	for (AnimationType& missile : m_missiles) {
		assign(missile.sprite);
	}
	// effects play once from their first frame and outfits animate with the walk: no shared timer
}

// ------------------------------------------------------------------ saving (map editor)

bool Assets::saveItems(const std::filesystem::path& manifestFile, std::string& error) const
{
	const std::filesystem::path directory = manifestFile.parent_path();
	std::map<std::string, ordered_json> itemsByFile;
	for (const ItemType* itemType : items.all()) {
		const std::string file = itemType->file.empty() ? NEW_ITEMS_FILE : itemType->file;
		auto [entry, inserted] = itemsByFile.try_emplace(file, ordered_json::array());
		entry->second.push_back(itemToJson(*itemType, settings.defaultMaxStack));
	}
	std::string newSheetsFile = sheetFiles.empty() ? NEW_SHEETS_FILE : sheetFiles.begin()->second;
	std::map<std::string, ordered_json> sheetsByFile;
	for (const auto& [name, path] : sheets) {
		const auto known = sheetFiles.find(name);
		const std::string& file = known == sheetFiles.end() ? newSheetsFile : known->second;
		auto [entry, inserted] = sheetsByFile.try_emplace(file, ordered_json::object());
		entry->second[name] = path;
	}

	std::set<std::string> touched;
	for (const auto& [file, content] : itemsByFile) {
		touched.insert(file);
	}
	for (const auto& [file, content] : sheetsByFile) {
		touched.insert(file);
	}
	std::vector<std::string> manifestFiles = m_files;
	bool manifestChanged = false;
	for (const std::string& file : touched) {
		ordered_json content = readOrderedJson(directory / file); // other sections of the file stay as they are
		if (const auto found = sheetsByFile.find(file); found != sheetsByFile.end()) {
			content["sheets"] = found->second;
		}
		if (const auto found = itemsByFile.find(file); found != itemsByFile.end()) {
			content["items"] = found->second;
		}
		if (!writeJsonFile(directory / file, content)) {
			error = "cannot write " + (directory / file).string();
			return false;
		}
		if (std::find(manifestFiles.begin(), manifestFiles.end(), file) == manifestFiles.end()) {
			manifestFiles.push_back(file);
			manifestChanged = true;
		}
	}
	if (manifestChanged &&
	    !writeJsonFile(manifestFile, ordered_json{{"version", ASSET_FORMAT_VERSION}, {"files", manifestFiles}})) {
		error = "cannot write " + manifestFile.string();
		return false;
	}
	return true;
}

} // namespace g2d
