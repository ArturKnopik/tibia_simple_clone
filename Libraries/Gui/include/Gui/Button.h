#pragma once
#include "Gui/Widget.h"

#include <functional>
#include <string>

namespace g2d::gui {

// Push button; `onClick` fires when the left button is released over it.
class Button : public Widget
{
public:
	explicit Button(std::string text = {}, std::function<void()> onClick = {});
	std::function<void()> onClick;
	void setText(std::string text) { m_text = std::move(text); }
	const std::string& text() const { return m_text; }
	void onDraw(const DrawContext& context) const override;
	void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
	sf::Color fillColor(const Theme& theme) const;
	std::string m_text;
};

} // namespace g2d::gui
