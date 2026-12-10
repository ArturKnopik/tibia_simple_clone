#pragma once
#include "Item/ItemType.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <map>
#include <memory>
#include <string>

namespace g2d {

// Loads the sprite sheets referenced by ItemTypes and builds batched quads (shared by Client and MapEditor).
class SpriteAtlas
{
public:
	bool load(const ItemTypes& types, const std::filesystem::path& root, std::string& error);
	bool loadSheet(const std::string& name, const std::filesystem::path& file, std::string& error);

	const sf::Texture* sheet(const std::string& name) const
	{
		auto found = m_sheets.find(name);
		return found == m_sheets.end() ? nullptr : found->second.get();
	}
	int columns(const std::string& name) const;
	int cellCount(const std::string& name) const;
	sf::IntRect cellRect(const std::string& sheetName, int index) const;
	// Source rect of an item sprite (multi-tile sprites span width x height cells; frames follow horizontally).
	sf::IntRect spriteRect(const ItemType& itemType, int frame = 0) const;

	// Appends a textured quad (two triangles) for an item type into `va`. timeMs selects the animation frame.
	void appendItem(sf::VertexArray& vertices, const ItemType& itemType, sf::Vector2f position,
	                int64_t timeMilliseconds, sf::Color color = sf::Color::White, float scale = 1.f) const;
	static void appendQuad(sf::VertexArray& vertices, sf::FloatRect destination, sf::IntRect source, sf::Color color);

	int tileSize = 32;

private:
	std::map<std::string, std::unique_ptr<sf::Texture>> m_sheets;
};

} // namespace g2d
