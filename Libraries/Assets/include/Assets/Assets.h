#pragma once
#include "Sprite/SpriteDefinition.h"
#include "Item/ItemType.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

namespace g2d {

constexpr int ASSET_FORMAT_VERSION = 3;

// A one-shot or looping animation (magic effect, missile) with its sprite.
struct AnimationType
{
	uint16_t id = 0;
	std::string name;
	SpriteDefinition sprite;
	std::string file;
};

constexpr int OUTFIT_DIRECTION_COUNT = 4; // north, east, south, west (Direction order)

// Creature look: one sprite per direction; frame 0 is standing, the other frames are shown in turn while
// walking (driven by the walk, not by a timer). Sprites larger than a tile extend up/left from the tile.
struct OutfitType
{
	uint16_t id = 0;
	std::string name;
	std::array<SpriteDefinition, OUTFIT_DIRECTION_COUNT> directions;
	std::string file;

	const SpriteDefinition& sprite(int direction) const
	{
		return directions[size_t(direction) % directions.size()];
	}
	int width() const; // largest sprite size over the directions, pixels
	int height() const;
};

// Writes a sprite definition in the form Assets::parseSprite reads: "x"/"y" for a single frame, otherwise the
// list of frames with their timing.
nlohmann::ordered_json spriteToJson(const SpriteDefinition& sprite);

// Settings shared by the whole game, from the "settings" section.
struct AssetSettings
{
	int tileSize = 32;
	uint16_t defaultMaxStack = DEFAULT_MAX_STACK;
	int missileMillisecondsPerTile = 60; // flight time of a missile per tile of distance
};

// Every asset definition of the game: items, outfits, magic effects, missiles, sprite sheets and settings.
//
// Data/assets.json is only a manifest: {"version": 3, "files": ["items/ground.json", "assets/outfits.json"]}.
// Each listed file holds any combination of sections ("settings", "sheets", "items", "outfits", "effects",
// "missiles", ...); none is required, and the sections of all files are merged. Ids and names must be unique
// per type across all files; item id 0 is reserved.
//
// New asset types plug in with registerSection: the loader hands every occurrence of the section, in every
// file, to its parser (sections with a lower order first, so settings and sheets are known when types are read).
//
// Assets are definitions only. Instances in the world (Item, a missile in flight, a creature's look) refer to
// them by id and keep their own state (count, animation phase, decay).
class Assets
{
public:
	Assets();
	Assets(const Assets&) = delete;
	Assets& operator=(const Assets&) = delete;

	// Context handed to a section parser.
	struct SectionSource
	{
		const std::string& file; // file name as listed in the manifest
		Assets& assets;
	};
	using SectionParser = std::function<void(const nlohmann::json& section, const SectionSource& source)>;
	struct Section
	{
		std::string key;
		int order = 100; // settings 0, sheets 10, built-in types 50
		SectionParser parse;
		std::function<void()> clear; // forget the loaded data (called before every load)
	};
	// Adds an asset type (or replaces the parser of a key). Throws on an empty key or a missing parser.
	void registerSection(Section section);
	bool hasSection(const std::string& key) const { return m_sections.contains(key); }

	// Loads the manifest and all files it lists; on failure the assets are left empty and `error` names the
	// file and the problem.
	bool load(const std::filesystem::path& manifestFile, std::string& error);
	// Map editor: writes the item types and the sheets back to the files they came from (keeping every other
	// section of those files) and adds new files to the manifest.
	bool saveItems(const std::filesystem::path& manifestFile, std::string& error) const;
	// Groups the looping animations (items, missiles) by frame count and frame duration and assigns each sprite
	// its group. Called by load(); call it again after editing sprites.
	void rebuildAnimationGroups();

	ItemTypes items;
	AssetSettings settings;
	std::map<std::string, std::string> sheets;     // sheet name -> image path relative to the data root
	std::map<std::string, std::string> sheetFiles; // sheet name -> asset file it is declared in

	const OutfitType* outfit(uint16_t id) const { return find(m_outfits, id); }
	const AnimationType* effect(uint16_t id) const { return find(m_effects, id); }
	const AnimationType* missile(uint16_t id) const { return find(m_missiles, id); }
	std::optional<uint16_t> outfitId(const std::string& name) const { return idOf(m_outfits, name); }
	std::optional<uint16_t> effectId(const std::string& name) const { return idOf(m_effects, name); }
	std::optional<uint16_t> missileId(const std::string& name) const { return idOf(m_missiles, name); }
	const std::vector<OutfitType>& outfits() const { return m_outfits; }
	const std::vector<AnimationType>& effects() const { return m_effects; }
	const std::vector<AnimationType>& missiles() const { return m_missiles; }

	const std::vector<AnimationGroup>& animationGroups() const { return m_animationGroups; }
	const std::vector<std::string>& files() const { return m_files; } // as listed in the manifest
	uint32_t hash() const { return m_hash; } // content hash of the manifest and all files (client/server check)

	// Reads a sprite definition (see SpriteDefinition). Fields missing from `spriteJson` come from `defaults`.
	SpriteDefinition parseSprite(const nlohmann::json& spriteJson, const SpriteDefinition& defaults) const;
	SpriteDefinition defaultSprite() const;

private:
	template <class T>
	static const T* find(const std::vector<T>& list, uint16_t id)
	{
		for (const T& entry : list) {
			if (entry.id == id) {
				return &entry;
			}
		}
		return nullptr;
	}
	template <class T>
	static std::optional<uint16_t> idOf(const std::vector<T>& list, const std::string& name)
	{
		for (const T& entry : list) {
			if (entry.name == name) {
				return entry.id;
			}
		}
		return std::nullopt;
	}

	void registerBuiltInSections();
	void clear();
	void validate() const;
	void parseSettings(const nlohmann::json& section, const std::string& file);
	void parseSheets(const nlohmann::json& section, const std::string& file);
	void parseItems(const nlohmann::json& section, const std::string& file);
	void parseOutfits(const nlohmann::json& section, const std::string& file);
	void parseAnimations(const nlohmann::json& section, const std::string& file, std::vector<AnimationType>& list,
	                     const char* what);

	std::map<std::string, Section> m_sections;
	std::vector<OutfitType> m_outfits;
	std::vector<AnimationType> m_effects;
	std::vector<AnimationType> m_missiles;
	std::vector<AnimationGroup> m_animationGroups;
	std::vector<std::string> m_files;
	std::map<std::string, std::string> m_settingFiles; // setting key -> file it is set in (duplicate check)
	uint32_t m_hash = 0;
};

} // namespace g2d
