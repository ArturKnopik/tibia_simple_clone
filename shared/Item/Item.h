#pragma once
#include "Core/Position.h"
#include "Core/Thing.h"
#include "Item/ItemType.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace g2d {

enum class TransitionType : uint8_t
{
	None = 0,
	Stairs,      // triggered on step, usually changes floor
	Ladder,      // triggered by "use"
	Teleport,    // triggered on step, moves anywhere in the world
	FloorChange, // holes / ramps, triggered on step
};
const char* transitionTypeName(TransitionType t);
bool parseTransitionType(const std::string& s, TransitionType& out);
inline bool transitionTriggersOnStep(TransitionType t)
{
	return t != TransitionType::None && t != TransitionType::Ladder;
}

struct Transition
{
	TransitionType type = TransitionType::None;
	Position dest;
	bool operator==(const Transition&) const = default;
};

class Item : public Thing
{
public:
	Item() = default;
	explicit Item(uint16_t typeId, uint16_t count = 1) : typeId(typeId), count(count) {}

	bool isItem() const override { return true; }

	uint16_t typeId = 0;
	uint16_t count = 1;    // stack size (1 for non-stackable items)
	uint16_t actionId = 0; // binds Lua action scripts (step/use)
	std::optional<Transition> transition;
	std::vector<std::pair<std::string, std::string>> props; // free-form properties set in the editor

	const std::string* prop(const std::string& key) const
	{
		for (auto& [k, v] : props) {
			if (k == key) {
				return &v;
			}
		}
		return nullptr;
	}
	// Plain items of the same type can share a stack; items with scripts, transitions or props never merge.
	bool canStackWith(const Item& other) const { return typeId == other.typeId && isPlain() && other.isPlain(); }
	bool isPlain() const { return !actionId && !transition && props.empty(); }

	bool operator==(const Item& o) const
	{
		return typeId == o.typeId && count == o.count && actionId == o.actionId && transition == o.transition &&
		       props == o.props;
	}
};

// Moves up to `amount` items from `source` onto `target` (same stackable type) without exceeding `maxStack`.
// Returns the number moved; the caller removes `source` when its count drops to 0.
uint16_t mergeStacks(Item& target, Item& source, uint16_t amount, uint16_t maxStack);

} // namespace g2d
