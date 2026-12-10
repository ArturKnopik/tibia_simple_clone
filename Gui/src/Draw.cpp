#include "Gui/Draw.h"

#include <SFML/Graphics/RectangleShape.hpp>
#include <SFML/Graphics/Text.hpp>
#include <cmath>
#include <string>

namespace g2d::gui {

namespace {

constexpr float ESTIMATED_CHAR_WIDTH = 0.55f; // of the text size, used without a font

sf::Text makeText(const sf::Font& font, std::string_view text, unsigned size)
{
	return sf::Text(font, sf::String(std::string(text)), size);
}

} // namespace

void fillRect(sf::RenderTarget& target, sf::FloatRect rectangle, sf::Color color)
{
	sf::RectangleShape shape(rectangle.size);
	shape.setPosition(rectangle.position);
	shape.setFillColor(color);
	target.draw(shape);
}

void drawBevel(sf::RenderTarget& target, sf::FloatRect rectangle, sf::Color fill, sf::Color topLeft,
               sf::Color bottomRight)
{
	const sf::Vector2f corner = rectangle.position, size = rectangle.size;
	fillRect(target, rectangle, fill);
	fillRect(target, {corner, {size.x, 1.f}}, topLeft);
	fillRect(target, {corner, {1.f, size.y}}, topLeft);
	fillRect(target, {{corner.x, corner.y + size.y - 1.f}, {size.x, 1.f}}, bottomRight);
	fillRect(target, {{corner.x + size.x - 1.f, corner.y}, {1.f, size.y}}, bottomRight);
}

float textWidth(const Theme& theme, std::string_view text, unsigned size)
{
	if (!theme.font) {
		return ESTIMATED_CHAR_WIDTH * float(size) * float(text.size());
	}
	return makeText(*theme.font, text, size).findCharacterPos(text.size()).x;
}

float lineHeight(const Theme& theme, unsigned size)
{
	return theme.font ? theme.font->getLineSpacing(size) : float(size) * 1.2f;
}

void drawString(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::Vector2f position,
                unsigned size, sf::Color color)
{
	if (!theme.font || text.empty()) {
		return;
	}
	sf::Text drawable = makeText(*theme.font, text, size);
	drawable.setFillColor(color);
	drawable.setOutlineColor(theme.textOutline);
	drawable.setOutlineThickness(1.f);
	drawable.setPosition({std::round(position.x), std::round(position.y)});
	target.draw(drawable);
}

void drawStringIn(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::FloatRect box, unsigned size,
                  sf::Color color, Align align)
{
	sf::Vector2f position = box.position;
	if (align != Align::Left) {
		const float free = box.size.x - textWidth(theme, text, size);
		position.x += align == Align::Center ? free / 2.f : free;
	}
	if (box.size.y > 0.f) {
		position.y += (box.size.y - lineHeight(theme, size)) / 2.f;
	}
	drawString(target, theme, text, position, size, color);
}

} // namespace g2d::gui
