#pragma once
#include "Gui/Widget.h"

#include <functional>
#include <string>

namespace g2d::gui {

// Movable frame with a title bar and an optional close button. Children are placed below the title bar.
class Window : public Widget
{
public:
	static constexpr float TITLE_HEIGHT = 20.f;

	explicit Window(std::string title = {}, bool closable = false);
	std::function<void()> onClose;
	void setTitle(std::string title) { m_title = std::move(title); }
	const std::string& title() const { return m_title; }
	void setDraggable(bool draggable) { m_draggable = draggable; }
	bool raisesOnClick() const override { return true; }

	void onLayout(sf::Vector2f parentSize) override;
	void onDraw(const DrawContext& context) const override;
	void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
	void onMouseDrag(sf::Vector2f local) override;
	void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
	sf::Vector2f clampToParent(sf::Vector2f position, sf::Vector2f parentSize) const;

	std::string m_title;
	bool m_draggable = true;
	bool m_dragging = false;
	sf::Vector2f m_dragOffset;
};

} // namespace g2d::gui
