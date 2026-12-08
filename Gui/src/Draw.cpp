#include "Gui/Draw.h"

#include <SFML/Graphics/RectangleShape.hpp>
#include <SFML/Graphics/Text.hpp>
#include <cmath>
#include <string>

namespace g2d::gui {

namespace {

constexpr float ESTIMATED_CHAR_WIDTH = 0.55f;  // of the text size, used without a font

sf::Text makeText(const sf::Font& font, std::string_view text, unsigned size) {
    return sf::Text(font, sf::String(std::string(text)), size);
}

}  // namespace

void fillRect(sf::RenderTarget& target, sf::FloatRect rect, sf::Color color) {
    sf::RectangleShape shape(rect.size);
    shape.setPosition(rect.position);
    shape.setFillColor(color);
    target.draw(shape);
}

void drawBevel(sf::RenderTarget& target, sf::FloatRect rect, sf::Color fill, sf::Color topLeft, sf::Color bottomRight) {
    const sf::Vector2f p = rect.position, s = rect.size;
    fillRect(target, rect, fill);
    fillRect(target, {p, {s.x, 1.f}}, topLeft);
    fillRect(target, {p, {1.f, s.y}}, topLeft);
    fillRect(target, {{p.x, p.y + s.y - 1.f}, {s.x, 1.f}}, bottomRight);
    fillRect(target, {{p.x + s.x - 1.f, p.y}, {1.f, s.y}}, bottomRight);
}

float textWidth(const Theme& theme, std::string_view text, unsigned size) {
    if (!theme.font) {
        return ESTIMATED_CHAR_WIDTH * float(size) * float(text.size());
    }
    return makeText(*theme.font, text, size).findCharacterPos(text.size()).x;
}

float lineHeight(const Theme& theme, unsigned size) {
    return theme.font ? theme.font->getLineSpacing(size) : float(size) * 1.2f;
}

void drawString(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::Vector2f pos, unsigned size, sf::Color color) {
    if (!theme.font || text.empty()) {
        return;
    }
    sf::Text t = makeText(*theme.font, text, size);
    t.setFillColor(color);
    t.setOutlineColor(theme.textOutline);
    t.setOutlineThickness(1.f);
    t.setPosition({std::round(pos.x), std::round(pos.y)});
    target.draw(t);
}

void drawStringIn(sf::RenderTarget& target, const Theme& theme, std::string_view text, sf::FloatRect box, unsigned size, sf::Color color,
                  Align align) {
    sf::Vector2f pos = box.position;
    if (align != Align::Left) {
        const float free = box.size.x - textWidth(theme, text, size);
        pos.x += align == Align::Center ? free / 2.f : free;
    }
    if (box.size.y > 0.f) {
        pos.y += (box.size.y - lineHeight(theme, size)) / 2.f;
    }
    drawString(target, theme, text, pos, size, color);
}

}  // namespace g2d::gui
