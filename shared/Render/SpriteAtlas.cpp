#include "Render/SpriteAtlas.h"

namespace g2d {

bool SpriteAtlas::loadSheet(const std::string& name, const std::filesystem::path& file, std::string& error)
{
	auto texture = std::make_unique<sf::Texture>();
	if (!texture->loadFromFile(file)) {
		error = "cannot load texture " + file.string();
		return false;
	}
	m_sheets[name] = std::move(texture);
	return true;
}

bool SpriteAtlas::load(const ItemTypes& types, const std::filesystem::path& root, std::string& error)
{
	tileSize = types.tileSize;
	for (auto& [name, relativePath] : types.sheets) {
		if (!loadSheet(name, root / relativePath, error)) {
			return false;
		}
	}
	return true;
}

int SpriteAtlas::columns(const std::string& name) const
{
	const sf::Texture* texture = sheet(name);
	return texture ? std::max(1, int(texture->getSize().x) / tileSize) : 1;
}

int SpriteAtlas::cellCount(const std::string& name) const
{
	const sf::Texture* texture = sheet(name);
	return texture ? columns(name) * (int(texture->getSize().y) / tileSize) : 0;
}

sf::IntRect SpriteAtlas::cellRect(const std::string& sheetName, int index) const
{
	const int columnCount = columns(sheetName);
	return sf::IntRect({(index % columnCount) * tileSize, (index / columnCount) * tileSize}, {tileSize, tileSize});
}

void SpriteAtlas::appendQuad(sf::VertexArray& vertices, sf::FloatRect destination, sf::IntRect source, sf::Color color)
{
	// Texture coordinates are pulled in by a hundredth of a texel. At non-integer zoom (fullscreen) a pixel
	// on a tile edge samples exactly at the cell border, and rounding could pick the neighbouring atlas
	// cell - often transparent, which showed up as thin dark lines between tiles. Invisible otherwise.
	constexpr float INSET = 0.01f;
	const float left = destination.position.x, top = destination.position.y, right = left + destination.size.x,
	            bottom = top + destination.size.y;
	const float textureLeft = float(source.position.x) + INSET, textureTop = float(source.position.y) + INSET;
	const float textureRight = float(source.position.x + source.size.x) - INSET,
	            textureBottom = float(source.position.y + source.size.y) - INSET;
	vertices.append(sf::Vertex{{left, top}, color, {textureLeft, textureTop}});
	vertices.append(sf::Vertex{{right, top}, color, {textureRight, textureTop}});
	vertices.append(sf::Vertex{{right, bottom}, color, {textureRight, textureBottom}});
	vertices.append(sf::Vertex{{left, top}, color, {textureLeft, textureTop}});
	vertices.append(sf::Vertex{{right, bottom}, color, {textureRight, textureBottom}});
	vertices.append(sf::Vertex{{left, bottom}, color, {textureLeft, textureBottom}});
}

sf::IntRect SpriteAtlas::spriteRect(const ItemType& itemType, int frame) const
{
	sf::IntRect rectangle = cellRect(itemType.sprite.sheet, itemType.sprite.index + frame * itemType.sprite.width);
	rectangle.size = {tileSize * itemType.sprite.width, tileSize * itemType.sprite.height};
	return rectangle;
}

void SpriteAtlas::appendItem(sf::VertexArray& vertices, const ItemType& itemType, sf::Vector2f position,
                             int64_t timeMilliseconds, sf::Color color, float scale) const
{
	const int frame = itemType.sprite.frames > 1
	                      ? int((timeMilliseconds / itemType.sprite.frameMilliseconds) % itemType.sprite.frames)
	                      : 0;
	const float scaledTileSize = float(tileSize) * scale;
	// anchored at the bottom-right tile: bigger sprites grow up and to the left
	const sf::Vector2f size(scaledTileSize * float(itemType.sprite.width),
	                        scaledTileSize * float(itemType.sprite.height));
	const sf::Vector2f origin(position.x - scaledTileSize * float(itemType.sprite.width - 1),
	                          position.y - scaledTileSize * float(itemType.sprite.height - 1));
	appendQuad(vertices, sf::FloatRect(origin, size), spriteRect(itemType, frame), color);
}

} // namespace g2d
