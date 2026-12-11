#pragma once
#include "Assets/Assets.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

namespace g2d {

// Loads the sprite sheets declared in the assets and builds batched quads (shared by Client and MapEditor).
class SpriteAtlas
{
public:
	bool load(const Assets& assets, const std::filesystem::path& root, std::string& error);
	bool loadSheet(const std::string& name, const std::filesystem::path& file, std::string& error);

	const sf::Texture* sheet(const std::string& name) const
	{
		auto found = m_sheets.find(name);
		return found == m_sheets.end() ? nullptr : found->second.get();
	}
	int columns(const std::string& name) const;
	int cellCount(const std::string& name) const;
	// Tile-grid cell of a sheet (used by the editor's tileset import).
	sf::IntRect cellRect(const std::string& sheetName, int index) const;
	// Source rectangle of one frame of a sprite.
	static sf::IntRect frameRect(const SpriteDefinition& sprite, int frame = 0);

	// Appends a frame of a sprite standing on the tile whose top-left corner is `position`: sprites larger than a
	// tile grow up and to the left from it. `scale` maps sheet pixels to target units.
	void appendSprite(sf::VertexArray& vertices, const SpriteDefinition& sprite, int frame, sf::Vector2f position,
	                  sf::Color color = sf::Color::White, float scale = 1.f) const;
	void appendItem(sf::VertexArray& vertices, const ItemType& itemType, sf::Vector2f position, int frame,
	                sf::Color color = sf::Color::White, float scale = 1.f) const
	{
		appendSprite(vertices, itemType.sprite, frame, position, color, scale);
	}
	static void appendQuad(sf::VertexArray& vertices, sf::FloatRect destination, sf::IntRect source, sf::Color color);

	int tileSize = 32;

private:
	std::map<std::string, std::unique_ptr<sf::Texture>> m_sheets;
};

} // namespace g2d
