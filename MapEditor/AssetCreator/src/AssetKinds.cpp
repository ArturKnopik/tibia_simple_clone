// Asset types of the Asset Creator: how a staged asset becomes a JSON entry, and how it extends an existing one.
#include "AssetCreator/AssetKinds.h"

#include <algorithm>

namespace g2d {

using ordered_json = nlohmann::ordered_json;

namespace {

constexpr int MAX_ITEM_ELEVATION = 64;
constexpr int MAX_ANIMATION_ID = 0xFF; // effects and missiles travel as one byte
const char* const DIRECTION_NAMES[OUTFIT_DIRECTION_COUNT] = {"north", "east", "south", "west"};
constexpr const char* ALL_DIRECTIONS = "all";

std::string sizeText(int width, int height) { return std::to_string(width) + "x" + std::to_string(height); }

ordered_json sizeJson(int width, int height)
{
	return width == height ? ordered_json(width) : ordered_json::array({width, height});
}

SpriteDefinition spriteOfChannel(const AssetGroup& group, const std::string& channel)
{
	SpriteDefinition sprite;
	sprite.sheet = group.sheet;
	sprite.width = group.width;
	sprite.height = group.height;
	sprite.frames = group.framesByChannel.at(channel);
	sprite.frameMilliseconds = group.frameMilliseconds;
	sprite.isSynchronised = group.isSynchronised;
	return sprite;
}

// Adds the frames the sprite does not have yet. The sheet and the frame size must match, and an animation keeps
// its timing. Returns true when frames were added.
bool appendFrames(SpriteDefinition& sprite, const AssetGroup& group, const std::vector<SpriteFrame>& frames,
                  const std::string& part)
{
	const std::string where = part.empty() ? "" : part + ": ";
	if (sprite.sheet != group.sheet) {
		throw AssetConflict(where + "the sheet differs ('" + sprite.sheet + "' in the file, '" + group.sheet +
		                    "' in the list)");
	}
	if (sprite.width != group.width || sprite.height != group.height) {
		throw AssetConflict(where + "the frame size differs (" + sizeText(sprite.width, sprite.height) +
		                    " in the file, " + sizeText(group.width, group.height) + " in the list)");
	}
	std::vector<SpriteFrame> added;
	for (const SpriteFrame& frame : frames) {
		const bool known = std::find(sprite.frames.begin(), sprite.frames.end(), frame) != sprite.frames.end() ||
		                   std::find(added.begin(), added.end(), frame) != added.end();
		if (!known) {
			added.push_back(frame);
		}
	}
	if (added.empty()) {
		return false;
	}
	if (sprite.frames.size() + added.size() > size_t(MAX_SPRITE_FRAMES)) {
		throw AssetConflict(where + "the sprite would have more than " + std::to_string(MAX_SPRITE_FRAMES) +
		                    " frames");
	}
	if (sprite.isAnimated() && sprite.frameMilliseconds != group.frameMilliseconds) {
		throw AssetConflict(where + "the frame time differs (" + std::to_string(sprite.frameMilliseconds) +
		                    " ms in the file, " + std::to_string(group.frameMilliseconds) + " ms in the list)");
	}
	if (!sprite.isAnimated()) {
		sprite.frameMilliseconds = group.frameMilliseconds;
		sprite.isSynchronised = group.isSynchronised;
	}
	sprite.frames.insert(sprite.frames.end(), added.begin(), added.end());
	return true;
}

void requireSameName(const ordered_json& entry, const AssetGroup& group)
{
	const std::string existingName = entry.value("name", std::string());
	if (!group.name.empty() && existingName != group.name) {
		throw AssetConflict("the name differs ('" + existingName + "' in the file, '" + group.name + "' in the list)");
	}
}

SpriteDefinition parseExistingSprite(const Assets& assets, const ordered_json& spriteJson,
                                     const SpriteDefinition& defaults)
{
	try {
		return assets.parseSprite(nlohmann::json::parse(spriteJson.dump()), defaults);
	} catch (const std::exception& exception) {
		throw AssetConflict(std::string("the existing sprite cannot be read: ") + exception.what());
	}
}

// ------------------------------------------------------------------ kinds with one sprite

// Items, effects and missiles: {"id", "name", ..., "sprite": {...}}.
class SingleSpriteKind : public AssetKind
{
public:
	ordered_json createEntry(const AssetGroup& group) const override
	{
		ordered_json entry = {{"id", group.id}, {"name", group.name}};
		writePropertiesBeforeSprite(entry, group.properties);
		entry["sprite"] = spriteToJson(spriteOfChannel(group, ""));
		writePropertiesAfterSprite(entry, group.properties);
		return entry;
	}

	ExtendResult extendEntry(ordered_json& entry, const AssetGroup& group, const Assets& assets) const override
	{
		requireSameName(entry, group);
		requireSameProperties(entry, group.properties);
		if (!entry.contains("sprite")) {
			throw AssetConflict("the existing definition has no sprite");
		}
		SpriteDefinition sprite = parseExistingSprite(assets, entry.at("sprite"), assets.defaultSprite());
		if (!appendFrames(sprite, group, group.framesByChannel.at(""), "")) {
			return ExtendResult::Unchanged;
		}
		entry["sprite"] = spriteToJson(sprite);
		return ExtendResult::Extended;
	}

protected:
	virtual void writePropertiesBeforeSprite(ordered_json& /*entry*/, const ordered_json& /*properties*/) const {}
	virtual void writePropertiesAfterSprite(ordered_json& /*entry*/, const ordered_json& /*properties*/) const {}
	virtual void requireSameProperties(const ordered_json& /*entry*/, const ordered_json& /*properties*/) const {}
};

class ItemKindAsset : public SingleSpriteKind
{
public:
	std::string key() const override { return "items"; }
	std::string label() const override { return "Item"; }
	std::string description() const override
	{
		return "Map objects, ground, weapons, armor and other things on tiles or in inventories. Weapon and armor "
		       "attributes are set by the scripts in Lua/items.";
	}
	std::string defaultFile() const override { return "items/imported.json"; }
	int minId() const override { return 1; } // 0 is reserved
	int maxId() const override { return UINT16_MAX; }
	bool namesMustBeUnique() const override { return false; } // scripts find the first type with a name

	ordered_json defaultProperties() const override
	{
		return {{"layer", "common"}, {"blocking", false}, {"movable", true},
		        {"stackable", false}, {"elevation", 0},   {"description", ""}};
	}
	std::vector<std::string> propertyOptions(const std::string& key) const override
	{
		if (key != "layer") {
			return {};
		}
		std::vector<std::string> layers;
		for (int kind = 0; kind < ITEM_KIND_COUNT; ++kind) {
			layers.push_back(itemKindName(ItemKind(kind)));
		}
		return layers;
	}
	void validateProperties(const ordered_json& properties, std::vector<std::string>& problems) const override
	{
		AssetKind::validateProperties(properties, problems);
		const ordered_json elevation = properties.value("elevation", ordered_json(0));
		if (elevation.is_number_integer() &&
		    (elevation.get<int>() < 0 || elevation.get<int>() > MAX_ITEM_ELEVATION)) {
			problems.push_back("elevation must be 0.." + std::to_string(MAX_ITEM_ELEVATION));
		}
	}

	std::set<int> usedIds(const Assets& assets) const override
	{
		std::set<int> ids;
		for (const ItemType* itemType : assets.items.all()) {
			ids.insert(itemType->id);
		}
		return ids;
	}
	std::optional<ExistingAsset> findExisting(const Assets& assets, int id) const override
	{
		if (id < 0 || id > UINT16_MAX) {
			return std::nullopt;
		}
		const ItemType* itemType = assets.items.get(uint16_t(id));
		return itemType ? std::optional(ExistingAsset{itemType->file, itemType->name}) : std::nullopt;
	}
	std::optional<int> findIdByName(const Assets& assets, const std::string& name) const override
	{
		const ItemType* itemType = assets.items.findByName(name);
		return itemType ? std::optional(int(itemType->id)) : std::nullopt;
	}

protected:
	void writePropertiesBeforeSprite(ordered_json& entry, const ordered_json& properties) const override
	{
		entry["kind"] = properties.value("layer", std::string("common"));
	}
	void writePropertiesAfterSprite(ordered_json& entry, const ordered_json& properties) const override
	{
		for (const char* flag : {"blocking", "movable", "stackable"}) {
			if (properties.value(flag, false)) {
				entry[flag] = true;
			}
		}
		if (const int elevation = properties.value("elevation", 0); elevation > 0) {
			entry["elevation"] = elevation;
		}
		if (const std::string text = properties.value("description", std::string()); !text.empty()) {
			entry["description"] = text;
		}
	}
	// The values the item has in the file (with the loader's defaults) must equal the staged ones.
	void requireSameProperties(const ordered_json& entry, const ordered_json& properties) const override
	{
		std::string differences;
		const auto compare = [&](const std::string& name, const ordered_json& inFile, const ordered_json& inList) {
			if (inFile != inList) {
				differences += (differences.empty() ? "" : ", ") + name + " is " + inFile.dump() +
				               " in the file but " + inList.dump() + " in the list";
			}
		};
		compare("layer", entry.value("kind", ordered_json("common")), properties.value("layer", ordered_json("common")));
		for (const char* flag : {"blocking", "movable", "stackable"}) {
			compare(flag, entry.value(flag, ordered_json(false)), properties.value(flag, ordered_json(false)));
		}
		compare("elevation", entry.value("elevation", ordered_json(0)), properties.value("elevation", ordered_json(0)));
		compare("description", entry.value("description", ordered_json("")),
		        properties.value("description", ordered_json("")));
		if (!differences.empty()) {
			throw AssetConflict("the properties differ: " + differences);
		}
	}
};

// Effects and missiles: animations with an id of one byte.
class AnimationKind : public SingleSpriteKind
{
public:
	using List = const std::vector<AnimationType>& (Assets::*)() const;
	AnimationKind(std::string key, std::string label, std::string description, List list) :
	    m_key(std::move(key)), m_label(std::move(label)), m_description(std::move(description)), m_list(list)
	{
	}
	std::string key() const override { return m_key; }
	std::string label() const override { return m_label; }
	std::string description() const override { return m_description; }
	std::string defaultFile() const override { return "assets/animations.json"; }
	int minId() const override { return 0; }
	int maxId() const override { return MAX_ANIMATION_ID; }

	std::set<int> usedIds(const Assets& assets) const override
	{
		std::set<int> ids;
		for (const AnimationType& animation : (assets.*m_list)()) {
			ids.insert(animation.id);
		}
		return ids;
	}
	std::optional<ExistingAsset> findExisting(const Assets& assets, int id) const override
	{
		for (const AnimationType& animation : (assets.*m_list)()) {
			if (animation.id == id) {
				return ExistingAsset{animation.file, animation.name};
			}
		}
		return std::nullopt;
	}
	std::optional<int> findIdByName(const Assets& assets, const std::string& name) const override
	{
		for (const AnimationType& animation : (assets.*m_list)()) {
			if (animation.name == name) {
				return animation.id;
			}
		}
		return std::nullopt;
	}

private:
	std::string m_key, m_label, m_description;
	List m_list;
};

// ------------------------------------------------------------------ outfits

// {"id", "name", "sheet", "size", "directions": {"north": {...}, "east": ..., "south": ..., "west": ...}}.
// A draft fills one direction, or all four when its frames hold north, east, south and west in turn.
class OutfitKind : public AssetKind
{
public:
	std::string key() const override { return "outfits"; }
	std::string label() const override { return "Outfit"; }
	std::string description() const override
	{
		return "Look of a character or monster: one sprite per direction, frame 0 standing, the others walking.";
	}
	std::string defaultFile() const override { return "assets/outfits.json"; }
	int minId() const override { return 0; }
	int maxId() const override { return UINT16_MAX; }

	ordered_json defaultProperties() const override { return {{"direction", ALL_DIRECTIONS}}; }
	std::vector<std::string> propertyOptions(const std::string& key) const override
	{
		if (key != "direction") {
			return {};
		}
		return {ALL_DIRECTIONS, "north", "east", "south", "west"};
	}
	std::string channelProperty() const override { return "direction"; }
	std::vector<std::string> channelsOf(const AssetDraft& draft) const override
	{
		const std::string direction = draft.properties.value("direction", std::string(ALL_DIRECTIONS));
		if (direction == ALL_DIRECTIONS) {
			return {DIRECTION_NAMES, DIRECTION_NAMES + OUTFIT_DIRECTION_COUNT};
		}
		return {direction};
	}
	void validateNewAsset(const AssetGroup& group, std::vector<std::string>& problems) const override
	{
		for (const char* direction : DIRECTION_NAMES) {
			if (!group.framesByChannel.contains(direction)) {
				problems.push_back(std::string("a new outfit needs every direction; \"") + direction +
				                   "\" is missing (add a draft with this direction and the same id)");
			}
		}
	}

	std::set<int> usedIds(const Assets& assets) const override
	{
		std::set<int> ids;
		for (const OutfitType& outfit : assets.outfits()) {
			ids.insert(outfit.id);
		}
		return ids;
	}
	std::optional<ExistingAsset> findExisting(const Assets& assets, int id) const override
	{
		if (id < 0 || id > UINT16_MAX) {
			return std::nullopt;
		}
		const OutfitType* outfit = assets.outfit(uint16_t(id));
		return outfit ? std::optional(ExistingAsset{outfit->file, outfit->name}) : std::nullopt;
	}
	std::optional<int> findIdByName(const Assets& assets, const std::string& name) const override
	{
		const auto id = assets.outfitId(name);
		return id ? std::optional(int(*id)) : std::nullopt;
	}

	ordered_json createEntry(const AssetGroup& group) const override
	{
		SpriteDefinition shared;
		shared.sheet = group.sheet;
		shared.width = group.width;
		shared.height = group.height;
		ordered_json directions = ordered_json::object();
		for (const char* direction : DIRECTION_NAMES) {
			directions[direction] = directionJson(spriteOfChannel(group, direction), shared);
		}
		return {{"id", group.id},
		        {"name", group.name},
		        {"sheet", group.sheet},
		        {"size", sizeJson(group.width, group.height)},
		        {"directions", directions}};
	}

	ExtendResult extendEntry(ordered_json& entry, const AssetGroup& group, const Assets& assets) const override
	{
		requireSameName(entry, group);
		ordered_json shared = ordered_json::object();
		for (const char* key : {"sheet", "size"}) {
			if (entry.contains(key)) {
				shared[key] = entry.at(key);
			}
		}
		const SpriteDefinition defaults = parseExistingSprite(assets, shared, assets.defaultSprite());
		ordered_json directions = entry.value("directions", ordered_json::object());
		bool extended = false;
		for (const auto& [direction, frames] : group.framesByChannel) {
			SpriteDefinition sprite = directions.contains(direction)
			                              ? parseExistingSprite(assets, directions.at(direction), defaults)
			                              : SpriteDefinition{defaults.sheet, defaults.width, defaults.height, {}};
			// outfit frames follow the walk, not a timer: the staged frame time does not matter
			AssetGroup walkGroup = group;
			walkGroup.frameMilliseconds = sprite.frameMilliseconds;
			walkGroup.isSynchronised = sprite.isSynchronised;
			if (appendFrames(sprite, walkGroup, frames, "direction \"" + direction + "\"")) {
				directions[direction] = directionJson(sprite, defaults);
				extended = true;
			}
		}
		if (!extended) {
			return ExtendResult::Unchanged;
		}
		entry["directions"] = directions;
		return ExtendResult::Extended;
	}

private:
	// Sprite of one direction without the sheet and size the outfit gives for all directions.
	static ordered_json directionJson(const SpriteDefinition& sprite, const SpriteDefinition& shared)
	{
		ordered_json json = spriteToJson(sprite);
		if (sprite.sheet == shared.sheet) {
			json.erase("sheet");
		}
		if (sprite.width == shared.width && sprite.height == shared.height) {
			json.erase("size");
		}
		return json;
	}
};

} // namespace

// ------------------------------------------------------------------ AssetKind

void AssetKind::validateProperties(const ordered_json& properties, std::vector<std::string>& problems) const
{
	if (!properties.is_object()) {
		problems.push_back("the properties must be an object");
		return;
	}
	const ordered_json defaults = defaultProperties();
	for (const auto& [key, value] : properties.items()) {
		if (!defaults.contains(key)) {
			problems.push_back("unknown property \"" + key + "\"");
			continue;
		}
		const ordered_json& fallback = defaults.at(key);
		if (fallback.is_boolean() && !value.is_boolean()) {
			problems.push_back("\"" + key + "\" must be true or false");
		} else if (fallback.is_number_integer() && !value.is_number_integer()) {
			problems.push_back("\"" + key + "\" must be a whole number");
		} else if (fallback.is_string()) {
			if (!value.is_string()) {
				problems.push_back("\"" + key + "\" must be text");
				continue;
			}
			const std::vector<std::string> options = propertyOptions(key);
			if (!options.empty() && std::find(options.begin(), options.end(), value.get<std::string>()) == options.end()) {
				std::string allowed;
				for (const std::string& option : options) {
					allowed += (allowed.empty() ? "" : ", ") + option;
				}
				problems.push_back("\"" + key + "\" must be one of: " + allowed);
			}
		}
	}
}

std::optional<int> AssetKind::nextFreeId(const Assets& assets, const std::set<int>& alsoTaken) const
{
	const std::set<int> used = usedIds(assets);
	for (int id = minId(); id <= maxId(); ++id) {
		if (!used.contains(id) && !alsoTaken.contains(id)) {
			return id;
		}
	}
	return std::nullopt;
}

// ------------------------------------------------------------------ registry

AssetKindRegistry AssetKindRegistry::withBuiltInKinds()
{
	AssetKindRegistry registry;
	registry.add(std::make_unique<ItemKindAsset>());
	registry.add(std::make_unique<OutfitKind>());
	registry.add(std::make_unique<AnimationKind>(
	    "effects", "Effect", "Animation played once on a tile (spells, hits, teleports).", &Assets::effects));
	registry.add(std::make_unique<AnimationKind>("missiles", "Missile",
	                                             "Animation flying between two tiles (arrows, spells).",
	                                             &Assets::missiles));
	return registry;
}

void AssetKindRegistry::add(std::unique_ptr<AssetKind> kind)
{
	if (!kind) {
		return;
	}
	for (std::unique_ptr<AssetKind>& existing : m_kinds) {
		if (existing->key() == kind->key()) {
			existing = std::move(kind);
			return;
		}
	}
	m_kinds.push_back(std::move(kind));
}

const AssetKind* AssetKindRegistry::find(const std::string& key) const
{
	for (const std::unique_ptr<AssetKind>& kind : m_kinds) {
		if (kind->key() == key) {
			return kind.get();
		}
	}
	return nullptr;
}

} // namespace g2d
