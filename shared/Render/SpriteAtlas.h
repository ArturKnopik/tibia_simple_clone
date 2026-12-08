#pragma once
#include <SFML/Graphics.hpp>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

#include "Item/ItemType.h"

namespace g2d {

// Loads the sprite sheets referenced by ItemTypes and builds batched quads (shared by Client and MapEditor).
class SpriteAtlas {
public:
    bool load(const ItemTypes& types, const std::filesystem::path& root, std::string& error);
    bool loadSheet(const std::string& name, const std::filesystem::path& file, std::string& error);

    const sf::Texture* sheet(const std::string& name) const {
        auto it = sheets_.find(name);
        return it == sheets_.end() ? nullptr : it->second.get();
    }
    int columns(const std::string& name) const;
    int cellCount(const std::string& name) const;
    sf::IntRect cellRect(const std::string& sheetName, int index) const;
    // Source rect of an item sprite (multi-tile sprites span width x height cells; frames follow horizontally).
    sf::IntRect spriteRect(const ItemType& t, int frame = 0) const;

    // Appends a textured quad (two triangles) for an item type into `va`. timeMs selects the animation frame.
    void appendItem(sf::VertexArray& va, const ItemType& t, sf::Vector2f pos, int64_t timeMs, sf::Color color = sf::Color::White,
                    float scale = 1.f) const;
    static void appendQuad(sf::VertexArray& va, sf::FloatRect dst, sf::IntRect src, sf::Color color);

    int tileSize = 32;

private:
    std::map<std::string, std::unique_ptr<sf::Texture>> sheets_;
};

}  // namespace g2d
