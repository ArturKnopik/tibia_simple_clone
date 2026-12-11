#pragma once
#include "Gui/Theme.h"
#include "Gui/Widget.h"

#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Window/Event.hpp>
#include <functional>

namespace g2d::gui {

// Owns the widget tree, routes SFML events to widgets and draws them in screen pixels.
//
//   gui.setViewSize(window size);  gui.setFont(&font);
//   auto& b = gui.root().add<Button>("OK", [] { ... });
//   per event:  if (gui.handleEvent(e)) continue;   // consumed by the GUI
//   per frame:  gui.update(dt); gui.draw(window);
class Gui
{
public:
	Gui();
	Gui(const Gui&) = delete;
	Gui& operator=(const Gui&) = delete;
	~Gui();

	Widget& root() { return m_root; }
	Theme& theme() { return m_theme; }
	const Theme& theme() const { return m_theme; }
	void setFont(const sf::Font* font) { m_theme.font = font; }
	void setViewSize(sf::Vector2f pixels);                  // size of the render target in pixels
	sf::Vector2f viewSize() const { return m_root.size(); } // in GUI units (pixels / scale)
	void setScale(float scale);                             // GUI units -> pixels (HUD scale), clamped to 0.25..4
	float scale() const { return m_scale; }

	// Returns true when the event was used by the GUI and should not reach the game.
	bool handleEvent(const sf::Event& event);
	void update(float deltaSeconds);
	void draw(sf::RenderTarget& target);
	float time() const { return m_time; }

	Widget* focused() const { return m_focused; }
	Widget* hovered() const { return m_hovered; }
	Widget* pressed() const { return m_pressed; }
	void setFocus(Widget* widget);
	void focusNext(bool backwards = false);

	// Top-most widget under a window pixel (nullptr: the game below gets the mouse).
	Widget* widgetAt(sf::Vector2i pixel) { return m_root.hitTest(toGui(pixel)); }
	sf::Vector2f toPixel(sf::Vector2f guiPoint) const { return guiPoint * m_scale; }
	sf::Vector2f mousePosition() const { return m_mouse; } // last known mouse position in GUI units

	// Drag & drop: a preview drawn above every widget at the mouse position until cleared.
	using DragPreview = std::function<void(const DrawContext& context, sf::Vector2f mouse)>;
	void setDragPreview(DragPreview preview) { m_dragPreview = std::move(preview); }
	void clearDragPreview() { m_dragPreview = nullptr; }
	bool isDragging() const { return static_cast<bool>(m_dragPreview); }

	// Called by a widget that is being destroyed.
	void forget(const Widget* widget);

private:
	bool onMousePressed(const sf::Event::MouseButtonPressed& mousePress);
	bool onMouseReleased(const sf::Event::MouseButtonReleased& mouseRelease);
	bool onMouseMoved(const sf::Event::MouseMoved& mouseMove);
	bool onMouseWheel(const sf::Event::MouseWheelScrolled& wheel);
	bool onKeyPressed(const sf::Event::KeyPressed& keyPress);
	bool onTextEntered(const sf::Event::TextEntered& textEvent);
	void dropInactiveWidgets();
	sf::Vector2f toGui(sf::Vector2i pixel) const { return sf::Vector2f(pixel) / m_scale; }

	Theme m_theme;
	float m_time = 0.f;
	float m_scale = 1.f;
	sf::Vector2f m_pixelSize;
	sf::Vector2f m_mouse;
	DragPreview m_dragPreview;
	Widget* m_focused = nullptr;
	Widget* m_hovered = nullptr;
	Widget* m_pressed = nullptr;
	sf::Mouse::Button m_pressedButton = sf::Mouse::Button::Left;
	Widget m_root; // declared last: destroyed first, while the pointers above are still valid
};

} // namespace g2d::gui
