#pragma once
#include "Sprite/SpriteDefinition.h"

#include <cstdint>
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

constexpr uint16_t DEFAULT_MAX_STACK = 100; // used when the asset settings set no "defaultMaxStack"
constexpr uint16_t NO_ITEM = 0;              // reserved: never the id of an item type; "decayTo": 0 removes the item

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

// Definition of an item, loaded from the "items" sections of the asset files (Assets). Items in the world are
// instances (Item) that refer to their type by id.
struct ItemType
{
	uint16_t id = 0;
	std::string name;
	ItemKind kind = ItemKind::Common;
	SpriteDefinition sprite;
	bool blocking = false;  // blocks movement
	bool movable = false;   // can be pushed/moved by players
	bool stackable = false; // has a count
	uint16_t maxStack = 1;  // items per stack: "maxStack" or the file's "defaultMaxStack" when stackable, else 1
	int elevation = 0;      // pixel height: items placed on top are drawn raised
	std::string description;
	// Decay: after `decayTime` milliseconds in the game an instance turns into `decayTo` (keeping its count,
	// action id, transition and properties), or disappears when `decayTo` is NO_ITEM. 0 = does not decay.
	uint32_t decayTime = 0;
	uint16_t decayTo = NO_ITEM;
	std::string file;          // asset file the type is defined in, relative to the manifest's folder
	ItemAttributes attributes; // server only, set by scripts

	bool decays() const { return decayTime > 0; }
};

// Registry of item types by id, shared by server, client and editor. Filled by Assets::load from the "items"
// sections of the asset files; tests may fill it by hand with add().
class ItemTypes
{
public:
	const ItemType* get(uint16_t id) const
	{
		return id < m_typesById.size() && m_typesById[id].id == id && id != 0 ? &m_typesById[id] : nullptr;
	}
	ItemType* getMutable(uint16_t id)
	{
		return id < m_typesById.size() && m_typesById[id].id == id && id != 0 ? &m_typesById[id] : nullptr;
	}
	void add(const ItemType& itemType);
	void remove(uint16_t id); // no effect for an unknown id
	// First type with this name (case-insensitive), null when there is none.
	const ItemType* findByName(const std::string& name) const;
	uint16_t nextFreeId() const;
	std::vector<const ItemType*> all() const;
	std::vector<ItemType*> allMutable();
	void clear() { m_typesById.clear(); }

	// Items per stack, 1 for unknown or non-stackable types.
	uint16_t maxStackOf(uint16_t typeId) const
	{
		const ItemType* type = get(typeId);
		return type ? type->maxStack : 1;
	}

private:
	std::vector<ItemType> m_typesById;
};

uint32_t fnv1a(const void* data, size_t length, uint32_t hash = 2166136261u);

} // namespace g2d
