#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Core/Position.h"
#include "Core/Thing.h"
#include "Item/ItemType.h"

namespace g2d {

enum class TransitionType : uint8_t {
    None = 0,
    Stairs,       // triggered on step, usually changes floor
    Ladder,       // triggered by "use"
    Teleport,     // triggered on step, same map
    MapChange,    // triggered on step, moves to another map
    FloorChange,  // holes / ramps, triggered on step
};
const char* transitionTypeName(TransitionType t);
bool parseTransitionType(const std::string& s, TransitionType& out);
inline bool transitionTriggersOnStep(TransitionType t) {
    return t != TransitionType::None && t != TransitionType::Ladder;
}

struct Transition {
    TransitionType type = TransitionType::None;
    Position dest;
    std::string destMap;  // empty = same map
    bool operator==(const Transition&) const = default;
};

class Item : public Thing {
public:
    Item() = default;
    explicit Item(uint16_t typeId, uint8_t count = 1) : typeId(typeId), count(count) {}

    bool isItem() const override { return true; }

    uint16_t typeId = 0;
    uint8_t count = 1;
    uint16_t actionId = 0;  // binds Lua action scripts (step/use)
    std::optional<Transition> transition;
    std::vector<std::pair<std::string, std::string>> props;  // free-form properties set in the editor

    const std::string* prop(const std::string& key) const {
        for (auto& [k, v] : props) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }
    bool operator==(const Item& o) const {
        return typeId == o.typeId && count == o.count && actionId == o.actionId && transition == o.transition && props == o.props;
    }
};

}  // namespace g2d
