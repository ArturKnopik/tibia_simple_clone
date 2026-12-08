#include "Item/Item.h"

namespace g2d {

static const char* kTransitionNames[] = {"none", "stairs", "ladder", "teleport", "mapchange", "floorchange"};

const char* transitionTypeName(TransitionType t) {
    return kTransitionNames[static_cast<int>(t)];
}

bool parseTransitionType(const std::string& s, TransitionType& out) {
    for (int i = 0; i < 6; ++i) {
        if (s == kTransitionNames[i]) {
            out = static_cast<TransitionType>(i);
            return true;
        }
    }
    return false;
}

}  // namespace g2d
