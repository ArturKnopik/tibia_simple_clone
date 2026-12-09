#pragma once
#include "Item/Item.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace g2d {

// Body slots a player can wear items in. Which item fits where is decided by the item's attributes
// (ItemAttributes::slot), assigned by the server scripts.
enum class EquipSlot : uint8_t
{
	Head = 0,
	Necklace,
	Body,
	Weapon,
	Shield,
	Legs,
	Feet,
	Ring
};
constexpr size_t EQUIP_SLOT_COUNT = 8;

const char* equipSlotName(EquipSlot slot); // "head", "necklace", "body", "weapon", "shield", "legs", "feet", "ring"
bool parseEquipSlot(const std::string& name, EquipSlot& out);
inline bool isValidEquipSlot(size_t slot) { return slot < EQUIP_SLOT_COUNT; }

// What a player wears: one item (or stack, e.g. arrows) per slot.
class Equipment
{
public:
	const std::optional<Item>& slot(EquipSlot slot) const { return m_slots[size_t(slot)]; }
	void setSlot(EquipSlot slot, std::optional<Item> item) { m_slots[size_t(slot)] = std::move(item); }
	void clear() { m_slots = {}; }

private:
	std::array<std::optional<Item>, EQUIP_SLOT_COUNT> m_slots;
};

} // namespace g2d
