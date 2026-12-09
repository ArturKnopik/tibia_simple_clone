#include "Item/Equipment.h"

namespace g2d {

namespace {

const char* const kSlotNames[EQUIP_SLOT_COUNT] = {"head",   "necklace", "body", "weapon",
                                                  "shield", "legs",     "feet", "ring"};

} // namespace

const char* equipSlotName(EquipSlot slot) { return isValidEquipSlot(size_t(slot)) ? kSlotNames[size_t(slot)] : "?"; }

bool parseEquipSlot(const std::string& name, EquipSlot& out)
{
	for (size_t i = 0; i < EQUIP_SLOT_COUNT; ++i) {
		if (name == kSlotNames[i]) {
			out = static_cast<EquipSlot>(i);
			return true;
		}
	}
	return false;
}

} // namespace g2d
