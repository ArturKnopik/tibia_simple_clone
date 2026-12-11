#include "Item/ItemType.h"

#include <algorithm>
#include <cctype>

namespace g2d {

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

void ItemTypes::add(const ItemType& itemType)
{
	if (m_typesById.size() <= itemType.id) {
		m_typesById.resize(itemType.id + 1);
	}
	m_typesById[itemType.id] = itemType;
}

void ItemTypes::remove(uint16_t id)
{
	if (get(id)) {
		m_typesById[id] = ItemType{};
	}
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

std::vector<ItemType*> ItemTypes::allMutable()
{
	std::vector<ItemType*> result;
	for (auto& itemType : m_typesById) {
		if (itemType.id != 0) {
			result.push_back(&itemType);
		}
	}
	return result;
}

} // namespace g2d
