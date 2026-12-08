#include "Item/ItemType.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace g2d {

using json = nlohmann::json;

static const char* kKindNames[] = {"ground", "border", "bottom", "common", "top"};

const char* itemKindName(ItemKind k) {
    return kKindNames[static_cast<int>(k)];
}

bool parseItemKind(const std::string& s, ItemKind& out) {
    for (int i = 0; i < ITEM_KIND_COUNT; ++i) {
        if (s == kKindNames[i]) {
            out = static_cast<ItemKind>(i);
            return true;
        }
    }
    return false;
}

uint32_t fnv1a(const void* data, size_t len, uint32_t h) {
    auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

namespace {

bool readTextFile(const std::filesystem::path& path, std::string& text) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
    return true;
}

void readSprite(const json& it, SpriteRef& sprite) {
    sprite.sheet = it.value("sheet", "");
    sprite.index = it.value("sprite", 0);
    sprite.frames = std::max(1, it.value("frames", 1));
    sprite.frameMs = std::max(16, it.value("frameMs", 250));
    sprite.width = std::clamp(it.value("width", 1), 1, 4);
    sprite.height = std::clamp(it.value("height", 1), 1, 4);
}

bool parseItemType(const json& it, ItemType& t, std::string& error) {
    t.id = it.at("id").get<uint16_t>();
    if (t.id == 0) {
        error = "item id 0 is reserved";
        return false;
    }
    t.name = it.value("name", "");
    if (!parseItemKind(it.value("kind", "common"), t.kind)) {
        error = "bad kind for item " + std::to_string(t.id);
        return false;
    }
    readSprite(it, t.sprite);
    t.blocking = it.value("blocking", false);
    t.movable = it.value("movable", false);
    t.stackable = it.value("stackable", false);
    t.elevation = it.value("elevation", 0);
    t.description = it.value("description", "");
    return true;
}

}  // namespace

bool ItemTypes::load(const std::filesystem::path& path, std::string& error) {
    std::string text;
    if (!readTextFile(path, text)) {
        error = "cannot open " + path.string();
        return false;
    }
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        error = "invalid JSON in " + path.string();
        return false;
    }
    try {
        if (!loadJson(j, error)) {
            return false;
        }
    } catch (const std::exception& e) {
        error = std::string("items.json: ") + e.what();
        return false;
    }
    hash_ = fnv1a(text.data(), text.size());
    return true;
}

bool ItemTypes::loadJson(const json& j, std::string& error) {
    byId_.clear();
    sheets.clear();
    tileSize = j.value("tileSize", 32);
    for (const auto& [k, v] : j.at("sheets").items()) {
        sheets[k] = v.get<std::string>();
    }
    for (const auto& it : j.at("items")) {
        ItemType t;
        if (!parseItemType(it, t, error)) {
            return false;
        }
        if (!t.sprite.sheet.empty() && !sheets.count(t.sprite.sheet)) {
            error = "unknown sheet for item " + std::to_string(t.id);
            return false;
        }
        if (get(t.id)) {
            error = "duplicate item id " + std::to_string(t.id);
            return false;
        }
        add(t);
    }
    return true;
}

bool ItemTypes::save(const std::filesystem::path& path) const {
    json j;
    j["version"] = 1;
    j["tileSize"] = tileSize;
    j["sheets"] = sheets;
    json items = json::array();
    for (auto* t : all()) {
        json it = {
            {"id", t->id}, {"name", t->name}, {"kind", itemKindName(t->kind)}, {"sheet", t->sprite.sheet}, {"sprite", t->sprite.index}};
        if (t->sprite.frames > 1) {
            it["frames"] = t->sprite.frames;
            it["frameMs"] = t->sprite.frameMs;
        }
        if (t->sprite.width > 1) {
            it["width"] = t->sprite.width;
        }
        if (t->sprite.height > 1) {
            it["height"] = t->sprite.height;
        }
        if (t->blocking) {
            it["blocking"] = true;
        }
        if (t->movable) {
            it["movable"] = true;
        }
        if (t->stackable) {
            it["stackable"] = true;
        }
        if (t->elevation) {
            it["elevation"] = t->elevation;
        }
        if (!t->description.empty()) {
            it["description"] = t->description;
        }
        items.push_back(it);
    }
    j["items"] = items;
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << j.dump(1) << "\n";
    return bool(out);
}

void ItemTypes::add(const ItemType& t) {
    if (byId_.size() <= t.id) {
        byId_.resize(t.id + 1);
    }
    byId_[t.id] = t;
}

uint16_t ItemTypes::nextFreeId() const {
    for (uint16_t i = 1; i < byId_.size(); ++i) {
        if (byId_[i].id != i) {
            return i;
        }
    }
    return static_cast<uint16_t>(std::max<size_t>(1, byId_.size()));
}

std::vector<const ItemType*> ItemTypes::all() const {
    std::vector<const ItemType*> r;
    for (auto& t : byId_) {
        if (t.id != 0) {
            r.push_back(&t);
        }
    }
    return r;
}

}  // namespace g2d
