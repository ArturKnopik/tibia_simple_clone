#pragma once

namespace g2d {

// Common base for everything that can live on a tile (TFS "Thing").
class Thing {
public:
    virtual ~Thing() = default;
    virtual bool isItem() const { return false; }
    virtual bool isCreature() const { return false; }
};

}  // namespace g2d
