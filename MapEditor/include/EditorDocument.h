#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Map/Map.h"

namespace g2d {

// Editable map document: all modifications go through here so they can be undone/redone.
// UI-independent (unit-tested).
class EditorDocument {
public:
    explicit EditorDocument(const ItemTypes& types) : types_(types) {}

    Map map;
    std::filesystem::path path;
    bool dirty = false;

    void newMap(const std::string& id, const std::string& name, uint16_t w, uint16_t h, uint16_t fillGround, uint8_t z = SURFACE_Z);
    bool load(const std::filesystem::path& file, std::string& error);
    bool save(const std::filesystem::path& file, std::string& error);

    // Grouping: everything between begin/end becomes one undo step (e.g. one brush stroke).
    void begin(const std::string& label);
    void end();

    bool placeItem(const Position& p, const Item& item);  // ground replaces; avoids stacking duplicates
    bool removeTopItem(const Position& p);
    bool removeItemAt(const Position& p, size_t index);
    bool shiftItem(const Position& p, size_t index, int delta);
    bool replaceItem(const Position& p, size_t index, const Item& item);  // edit properties
    bool setFlags(const Position& p, uint8_t flags);
    bool clearTile(const Position& p);
    void resize(uint16_t w, uint16_t h);

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::string undoLabel() const { return undo_.empty() ? "" : undo_.back().label; }

    // Clipboard (rectangle on one floor)
    void copy(int x0, int y0, int x1, int y1, int z);
    void cut(int x0, int y0, int x1, int y1, int z);
    void erase(int x0, int y0, int x1, int y1, int z);
    void paste(const Position& at);
    bool hasClipboard() const { return !clipboard_.empty(); }

    // Problems such as transitions pointing at non-walkable tiles.
    std::vector<std::string> validate() const;

private:
    struct TileState {
        bool exists = false;
        std::vector<Item> items;
        uint8_t flags = 0;
        bool operator==(const TileState&) const = default;
    };
    struct Change {
        Position pos;
        TileState before, after;
    };
    struct Op {
        std::string label;
        std::vector<Change> changes;
        uint16_t oldW = 0, oldH = 0, newW = 0, newH = 0;
    };
    struct ClipTile {
        int dx, dy;
        std::vector<Item> items;
        uint8_t flags;
    };

    TileState capture(const Position& p) const;
    void apply(const Position& p, const TileState& s);
    Tile* touch(const Position& p, bool create);  // records the before-state and returns the tile
    void autoBegin();
    void autoEnd();

    const ItemTypes& types_;
    std::vector<Op> undo_, redo_;
    std::optional<Op> current_;
    std::unordered_map<Position, size_t, PositionHash> touched_;
    int depth_ = 0;
    bool autoOp_ = false;
    std::vector<ClipTile> clipboard_;
    static constexpr size_t MAX_UNDO = 300;
};

}  // namespace g2d
