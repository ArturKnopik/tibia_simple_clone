#include "Render/SpriteAtlas.h"

namespace g2d {

bool SpriteAtlas::loadSheet(const std::string& name, const std::filesystem::path& file, std::string& error) {
    auto tex = std::make_unique<sf::Texture>();
    if (!tex->loadFromFile(file)) {
        error = "cannot load texture " + file.string();
        return false;
    }
    sheets_[name] = std::move(tex);
    return true;
}

bool SpriteAtlas::load(const ItemTypes& types, const std::filesystem::path& root, std::string& error) {
    tileSize = types.tileSize;
    for (auto& [name, rel] : types.sheets) {
        if (!loadSheet(name, root / rel, error)) {
            return false;
        }
    }
    return true;
}

int SpriteAtlas::columns(const std::string& name) const {
    const sf::Texture* t = sheet(name);
    return t ? std::max(1, int(t->getSize().x) / tileSize) : 1;
}

int SpriteAtlas::cellCount(const std::string& name) const {
    const sf::Texture* t = sheet(name);
    return t ? columns(name) * (int(t->getSize().y) / tileSize) : 0;
}

sf::IntRect SpriteAtlas::cellRect(const std::string& sheetName, int index) const {
    const int cols = columns(sheetName);
    return sf::IntRect({(index % cols) * tileSize, (index / cols) * tileSize}, {tileSize, tileSize});
}

void SpriteAtlas::appendQuad(sf::VertexArray& va, sf::FloatRect dst, sf::IntRect src, sf::Color color) {
    // Texture coordinates are pulled in by a hundredth of a texel. At non-integer zoom (fullscreen) a pixel
    // on a tile edge samples exactly at the cell border, and rounding could pick the neighbouring atlas
    // cell - often transparent, which showed up as thin dark lines between tiles. Invisible otherwise.
    constexpr float INSET = 0.01f;
    const float l = dst.position.x, t = dst.position.y, r = l + dst.size.x, b = t + dst.size.y;
    const float u0 = float(src.position.x) + INSET, v0 = float(src.position.y) + INSET;
    const float u1 = float(src.position.x + src.size.x) - INSET, v1 = float(src.position.y + src.size.y) - INSET;
    va.append(sf::Vertex{{l, t}, color, {u0, v0}});
    va.append(sf::Vertex{{r, t}, color, {u1, v0}});
    va.append(sf::Vertex{{r, b}, color, {u1, v1}});
    va.append(sf::Vertex{{l, t}, color, {u0, v0}});
    va.append(sf::Vertex{{r, b}, color, {u1, v1}});
    va.append(sf::Vertex{{l, b}, color, {u0, v1}});
}

sf::IntRect SpriteAtlas::spriteRect(const ItemType& t, int frame) const {
    sf::IntRect r = cellRect(t.sprite.sheet, t.sprite.index + frame * t.sprite.width);
    r.size = {tileSize * t.sprite.width, tileSize * t.sprite.height};
    return r;
}

void SpriteAtlas::appendItem(sf::VertexArray& va, const ItemType& t, sf::Vector2f pos, int64_t timeMs, sf::Color color, float scale) const {
    const int frame = t.sprite.frames > 1 ? int((timeMs / t.sprite.frameMs) % t.sprite.frames) : 0;
    const float s = float(tileSize) * scale;
    // anchored at the bottom-right tile: bigger sprites grow up and to the left
    const sf::Vector2f size(s * float(t.sprite.width), s * float(t.sprite.height));
    const sf::Vector2f origin(pos.x - s * float(t.sprite.width - 1), pos.y - s * float(t.sprite.height - 1));
    appendQuad(va, sf::FloatRect(origin, size), spriteRect(t, frame), color);
}

}  // namespace g2d
