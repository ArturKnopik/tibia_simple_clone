#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

namespace g2d {

// Stack layer of an item on a tile (TFS-like "stack order"). Lower layers are drawn first.
// Creatures are drawn between Common and Top; effects are client-side only and drawn last.
enum class ItemKind : uint8_t {
    Ground = 0,  // exactly one per tile, replaced on insert
    Border = 1,  // ground decoration (borders, flowers)
    Bottom = 2,  // static objects: walls, trees, stairs (TFS "alwaysOnBottom")
    Common = 3,  // normal / movable items, newest on top
    Top = 4,     // displayed above creatures (archways, roofs, tree tops)
};
constexpr int ITEM_KIND_COUNT = 5;

const char* itemKindName(ItemKind k);
bool parseItemKind(const std::string& s, ItemKind& out);

struct SpriteRef {
    std::string sheet;  // key into ItemTypes::sheets
    int index = 0;      // cell index in the sheet (row-major)
    int frames = 1;     // animation frames (consecutive cells)
    int frameMs = 250;
    int width = 1;  // size in tiles; larger sprites extend up/left from the tile (classic 2D MMO style)
    int height = 1;
};

struct ItemType {
    uint16_t id = 0;
    std::string name;
    ItemKind kind = ItemKind::Common;
    SpriteRef sprite;
    bool blocking = false;   // blocks movement
    bool movable = false;    // can be pushed/moved by players
    bool stackable = false;  // has a count
    int elevation = 0;       // pixel height: items placed on top are drawn raised (TFS "hasHeight")
    std::string description;
};

// Registry of item types. Loaded from Data/items.json, shared by server, client and editor.
class ItemTypes {
public:
    bool load(const std::filesystem::path& path, std::string& error);
    bool save(const std::filesystem::path& path) const;

    const ItemType* get(uint16_t id) const { return id < byId_.size() && byId_[id].id == id && id != 0 ? &byId_[id] : nullptr; }
    ItemType* getMutable(uint16_t id) { return id < byId_.size() && byId_[id].id == id && id != 0 ? &byId_[id] : nullptr; }
    void add(const ItemType& t);
    uint16_t nextFreeId() const;
    std::vector<const ItemType*> all() const;

    int tileSize = 32;
    std::map<std::string, std::string> sheets;  // sheet name -> path relative to data root
    uint32_t hash() const { return hash_; }     // content hash used for client/server version check

private:
    bool loadJson(const nlohmann::json& j, std::string& error);

    std::vector<ItemType> byId_;
    uint32_t hash_ = 0;
};

uint32_t fnv1a(const void* data, size_t len, uint32_t h = 2166136261u);

}  // namespace g2d
