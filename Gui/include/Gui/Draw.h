#pragma once
#include "Gui/Theme.h"

#include <SFML/Graphics/Rect.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <string_view>

namespace g2d::gui {

enum class Align
{
	Left,
	Center,
	Right
};

void fillRect(sf::RenderTarget& target, sf::FloatRect rectangle, sf::Color color);
// Filled box with a 1 px border: `topLeft` on the top/left edges, `bottomRight` on the others.
void drawBevel(sf::RenderTarget& target, sf::FloatRect rectangle, sf::Color fill, sf::Color topLeft,
               sf::Color bottomRight);

// Advance width of `text` (estimated when the theme has no font).
float textWidth(const Theme& theme, std::string_view text, unsigned size);
float lineHeight(const Theme& theme, unsigned size);
void drawString(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::Vector2f position,
                unsigned size, sf::Color color);
// Draws text aligned horizontally inside `box` and centred vertically (top-aligned when box height is 0).
void drawStringIn(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::FloatRect box, unsigned size,
                  sf::Color color, Align align);

} // namespace g2d::gui
