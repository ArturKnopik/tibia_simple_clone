#include "Item/Item.h"

#include <algorithm>

namespace g2d {

static const char* kTransitionNames[] = {"none", "stairs", "ladder", "teleport", "floorchange"};

const char* transitionTypeName(TransitionType type) { return kTransitionNames[static_cast<int>(type)]; }

bool parseTransitionType(const std::string& text, TransitionType& out)
{
	for (int i = 0; i < int(std::size(kTransitionNames)); ++i) {
		if (text == kTransitionNames[i]) {
			out = static_cast<TransitionType>(i);
			return true;
		}
	}
	return false;
}

uint16_t mergeStacks(Item& target, Item& source, uint16_t amount, uint16_t maxStack)
{
	if (!target.canStackWith(source) || target.count >= maxStack) {
		return 0;
	}
	const uint16_t moved = std::min<uint16_t>({amount, source.count, uint16_t(maxStack - target.count)});
	target.count = uint16_t(target.count + moved);
	source.count = uint16_t(source.count - moved);
	return moved;
}

} // namespace g2d
