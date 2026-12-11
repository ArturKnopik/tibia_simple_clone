#pragma once
#include "AssetCreator/AssetDraft.h"
#include "Assets/Assets.h"

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace g2d {

// The drafts of the staging list that describe the same asset (same kind and id), merged into one definition.
struct AssetGroup
{
	std::string kind;
	int id = 0;
	std::string name;
	std::string sheet; // sheet name the image is registered as
	int width = 0;     // frame size, pixels
	int height = 0;
	int frameMilliseconds = DEFAULT_FRAME_MILLISECONDS;
	bool isSynchronised = true;
	nlohmann::ordered_json properties = nlohmann::ordered_json::object(); // without the channel property
	// Frames per channel: "" for kinds with a single sprite, the direction for outfits. Kept in list order.
	std::map<std::string, std::vector<SpriteFrame>> framesByChannel;
	std::vector<size_t> draftIndices; // positions in the staging list
};

// Where an asset with a given id is defined already.
struct ExistingAsset
{
	std::string file; // relative to Data/
	std::string name;
};

// A draft cannot be merged into an existing definition (different name, sheet, frame size or properties).
class AssetConflict : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

enum class ExtendResult
{
	Extended,  // frames were added
	Unchanged, // the definition already holds every frame of the drafts
};

// One asset type the Asset Creator can produce. Each kind maps to a section of the asset files ("items",
// "outfits", ...) and knows how to write a new entry and how to extend an existing one. New types plug in by
// adding a kind to the AssetKindRegistry; the editor draws their properties from defaultProperties().
class AssetKind
{
public:
	virtual ~AssetKind() = default;
	virtual std::string key() const = 0;         // section key in the asset files
	virtual std::string label() const = 0;       // name in the editor
	virtual std::string description() const = 0; // what the type is used for
	virtual std::string defaultFile() const = 0; // file new assets go to, relative to Data/
	virtual int minId() const = 0;
	virtual int maxId() const = 0;
	// Two assets of the kind may not share a name (the loader rejects it); otherwise only a warning.
	virtual bool namesMustBeUnique() const { return true; }

	// Kind specific properties with their default values; booleans, integers and strings are supported.
	virtual nlohmann::ordered_json defaultProperties() const { return nlohmann::ordered_json::object(); }
	// Allowed values of a string property; empty = free text.
	virtual std::vector<std::string> propertyOptions(const std::string& /*key*/) const { return {}; }
	// Property that sends the frames of a draft to different parts of the asset (outfit directions); "" = none.
	virtual std::string channelProperty() const { return {}; }
	// Channels the frames of a draft go to; the frames are split evenly among them, in order.
	virtual std::vector<std::string> channelsOf(const AssetDraft& /*draft*/) const { return {""}; }

	// Checks the kind specific properties of one draft against defaultProperties().
	virtual void validateProperties(const nlohmann::ordered_json& properties, std::vector<std::string>& problems) const;
	// Checks that the merged drafts make a complete new asset (an outfit needs every direction).
	virtual void validateNewAsset(const AssetGroup& /*group*/, std::vector<std::string>& /*problems*/) const {}

	virtual std::set<int> usedIds(const Assets& assets) const = 0;
	virtual std::optional<ExistingAsset> findExisting(const Assets& assets, int id) const = 0;
	virtual std::optional<int> findIdByName(const Assets& assets, const std::string& name) const = 0;

	// JSON entry of a new asset.
	virtual nlohmann::ordered_json createEntry(const AssetGroup& group) const = 0;
	// Adds the frames of the group to an existing entry of the section. Throws AssetConflict when the two
	// definitions do not match; `entry` is unchanged then.
	virtual ExtendResult extendEntry(nlohmann::ordered_json& entry, const AssetGroup& group,
	                                 const Assets& assets) const = 0;

	// Lowest id from minId() that is neither used by the assets nor in `alsoTaken`.
	std::optional<int> nextFreeId(const Assets& assets, const std::set<int>& alsoTaken) const;
};

// The asset types known to the Asset Creator.
class AssetKindRegistry
{
public:
	// Items (also weapons and armor), outfits (characters, monsters), effects and missiles.
	static AssetKindRegistry withBuiltInKinds();

	void add(std::unique_ptr<AssetKind> kind); // replaces a kind with the same key
	const AssetKind* find(const std::string& key) const;
	const std::vector<std::unique_ptr<AssetKind>>& kinds() const { return m_kinds; }

private:
	std::vector<std::unique_ptr<AssetKind>> m_kinds;
};

} // namespace g2d
