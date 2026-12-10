#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

namespace g2d {

// Stack layer of an item on a tile . Lower layers are drawn first.
// Creatures are drawn between Common and Top; effects are client-side only and drawn last.
enum class ItemKind : uint8_t
{
	Ground = 0, // exactly one per tile, replaced on insert
	Border = 1, // ground decoration (borders, flowers)
	Bottom = 2, // static objects: walls, trees, stairs
	Common = 3, // normal / movable items, newest on top
	Top = 4,    // displayed above creatures (archways, roofs, tree tops)
};
constexpr int ITEM_KIND_COUNT = 5;

const char* itemKindName(ItemKind kind);
bool parseItemKind(const std::string& text, ItemKind& out);

constexpr uint16_t DEFAULT_MAX_STACK = 100; // used when items.json sets no "defaultMaxStack"

struct SpriteRef
{
	std::string sheet; // key into ItemTypes::sheets
	int index = 0;     // cell index in the sheet (row-major)
	int frames = 1;    // animation frames (consecutive cells)
	int frameMilliseconds = 250;
	int width = 1; // size in tiles; larger sprites extend up/left from the tile (classic 2D MMO style)
	int height = 1;
};

enum class EquipSlot : uint8_t;

// Game attributes of an item type. They are not part of the JSON asset files: the server scripts assign them
// at startup (Lua/items/*.lua), so the client and the editor never see them.
struct ItemAttributes
{
	std::optional<EquipSlot> slot; // where the item can be worn; none = not wearable
	int attack = 0;                // added to the melee damage of the wearer
	int defense = 0;               // chance to block a hit, in percent
	int armor = 0;                 // flat damage reduction (a random part of it per hit)
	int maxHealth = 0;             // bonus maximum health
	int speed = 0;                 // walking speed bonus in percent (negative = slower)
	bool operator==(const ItemAttributes&) const = default;
};

struct ItemType
{
	uint16_t id = 0;
	std::string name;
	ItemKind kind = ItemKind::Common;
	SpriteRef sprite;
	bool blocking = false;  // blocks movement
	bool movable = false;   // can be pushed/moved by players
	bool stackable = false; // has a count
	uint16_t maxStack = 1;  // items per stack: "maxStack" or the file's "defaultMaxStack" when stackable, else 1
	int elevation = 0;      // pixel height: items placed on top are drawn raised
	std::string description;
	std::string file;          // sub-file of items.json the type is defined in ("" = items.json itself)
	ItemAttributes attributes; // server only, set by scripts
};

struct JsonDocument;

// Registry of item types, shared by server, client and editor. Data/items.json holds the shared settings
// (tileSize, sheets) and lists the sub-files ("files") that define the item types, e.g.
// Data/items/ground.json = {"items": [...]} (or a single item object). See Serialization/JsonManifest.h.
class ItemTypes
{
public:
	bool load(const std::filesystem::path& mainFile, std::string& error);
	// Writes items.json and every sub-file; types are written back to the file they came from.
	bool save(const std::filesystem::path& mainFile) const;

	const ItemType* get(uint16_t id) const
	{
		return id < m_typesById.size() && m_typesById[id].id == id && id != 0 ? &m_typesById[id] : nullptr;
	}
	ItemType* getMutable(uint16_t id)
	{
		return id < m_typesById.size() && m_typesById[id].id == id && id != 0 ? &m_typesById[id] : nullptr;
	}
	void add(const ItemType& itemType);
	// First type with this name (case-insensitive), null when there is none.
	const ItemType* findByName(const std::string& name) const;
	uint16_t nextFreeId() const;
	std::vector<const ItemType*> all() const;

	// Items per stack, 1 for unknown or non-stackable types.
	uint16_t maxStackOf(uint16_t typeId) const
	{
		const ItemType* type = get(typeId);
		return type ? type->maxStack : 1;
	}

	int tileSize = 32;
	uint16_t defaultMaxStack = DEFAULT_MAX_STACK;
	std::map<std::string, std::string> sheets; // sheet name -> path relative to data root
	std::vector<std::string> files;            // sub-files listed in items.json, in order
	uint32_t hash() const { return m_hash; }   // content hash of all files, for the client/server check

private:
	bool loadDocument(const JsonDocument& document, std::string& error);

	std::vector<ItemType> m_typesById;
	uint32_t m_hash = 0;
};

uint32_t fnv1a(const void* data, size_t length, uint32_t hash = 2166136261u);

} // namespace g2d
