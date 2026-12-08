#pragma once
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Window/Event.hpp>

#include "Gui/Theme.h"
#include "Gui/Widget.h"

namespace g2d::gui {

// Owns the widget tree, routes SFML events to widgets and draws them in screen pixels.
//
//   gui.setViewSize(window size);  gui.setFont(&font);
//   auto& b = gui.root().add<Button>("OK", [] { ... });
//   per event:  if (gui.handleEvent(e)) continue;   // consumed by the GUI
//   per frame:  gui.update(dt); gui.draw(window);
class Gui {
public:
    Gui();
    Gui(const Gui&) = delete;
    Gui& operator=(const Gui&) = delete;
    ~Gui();

    Widget& root() { return root_; }
    Theme& theme() { return theme_; }
    const Theme& theme() const { return theme_; }
    void setFont(const sf::Font* font) { theme_.font = font; }
    void setViewSize(sf::Vector2f pixels);                  // size of the render target in pixels
    sf::Vector2f viewSize() const { return root_.size(); }  // in GUI units (pixels / scale)
    void setScale(float scale);                             // GUI units -> pixels (HUD scale), clamped to 0.25..4
    float scale() const { return scale_; }

    // Returns true when the event was used by the GUI and should not reach the game.
    bool handleEvent(const sf::Event& event);
    void update(float dt);
    void draw(sf::RenderTarget& target);
    float time() const { return time_; }

    Widget* focused() const { return focused_; }
    Widget* hovered() const { return hovered_; }
    Widget* pressed() const { return pressed_; }
    void setFocus(Widget* widget);
    void focusNext(bool backwards = false);

    // Called by a widget that is being destroyed.
    void forget(const Widget* widget);

private:
    bool onMousePressed(const sf::Event::MouseButtonPressed& m);
    bool onMouseReleased(const sf::Event::MouseButtonReleased& m);
    bool onMouseMoved(const sf::Event::MouseMoved& m);
    bool onMouseWheel(const sf::Event::MouseWheelScrolled& m);
    bool onKeyPressed(const sf::Event::KeyPressed& k);
    bool onTextEntered(const sf::Event::TextEntered& t);
    void dropInactiveWidgets();
    sf::Vector2f toGui(sf::Vector2i pixel) const { return sf::Vector2f(pixel) / scale_; }

    Theme theme_;
    float time_ = 0.f;
    float scale_ = 1.f;
    sf::Vector2f pixelSize_;
    Widget* focused_ = nullptr;
    Widget* hovered_ = nullptr;
    Widget* pressed_ = nullptr;
    sf::Mouse::Button pressedButton_ = sf::Mouse::Button::Left;
    Widget root_;  // declared last: destroyed first, while the pointers above are still valid
};

}  // namespace g2d::gui
