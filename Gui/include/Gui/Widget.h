#pragma once
#include <SFML/Graphics/Rect.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Window/Event.hpp>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Gui/Theme.h"

namespace g2d::gui {

class Gui;

// Where a widget sits inside its parent. The anchored position is factor * (parentSize - size) + offset,
// so right/bottom anchors use negative offsets to keep a margin.
enum class Anchor { TopLeft, Top, TopRight, Left, Center, Right, BottomLeft, Bottom, BottomRight };

struct DrawContext {
    sf::RenderTarget& target;
    const Theme& theme;
    float time = 0.f;  // seconds since the Gui was created (caret blink)
};

// Base of the retained widget tree. A widget owns its children; positions are relative to the parent.
// Custom widgets derive from it and override the on...() hooks (see Gui/README.md).
// Do not remove a widget from inside one of its own callbacks.
class Widget {
public:
    Widget() = default;
    Widget(const Widget&) = delete;
    Widget& operator=(const Widget&) = delete;
    virtual ~Widget();

    // --- tree
    template <class T, class... Args>
    T& add(Args&&... args) {
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref = *child;
        adopt(std::move(child));
        return ref;
    }
    Widget& adopt(std::unique_ptr<Widget> child);  // takes ownership, returns the child
    void remove(Widget& child);
    void clearChildren();
    const std::vector<std::unique_ptr<Widget>>& children() const { return children_; }
    Widget* parent() const { return parent_; }
    Gui* gui() const { return gui_; }

    // --- lookup by id (ids are free-form names, e.g. from a JSON layout)
    void setId(std::string id) { id_ = std::move(id); }
    const std::string& id() const { return id_; }
    Widget* find(std::string_view id);  // this widget or a descendant, depth first
    template <class T>
    T* findAs(std::string_view id) {
        return dynamic_cast<T*>(find(id));
    }

    // --- geometry
    void setPosition(sf::Vector2f position);  // drops the anchor
    void setSize(sf::Vector2f size) { size_ = size; }
    void setAnchor(Anchor anchor, sf::Vector2f offset = {});
    void setFillParent(bool fill) { fillParent_ = fill; }
    sf::Vector2f position() const { return position_; }
    sf::Vector2f size() const { return size_; }
    sf::Vector2f globalPosition() const;
    sf::FloatRect globalBounds() const { return {globalPosition(), size_}; }
    bool contains(sf::Vector2f global) const;

    // --- state
    void setVisible(bool visible) { visible_ = visible; }
    bool isVisible() const;  // false when the widget or any ancestor is hidden
    bool isVisibleSelf() const { return visible_; }
    void setEnabled(bool enabled) { enabled_ = enabled; }
    bool isEnabled() const;                                                          // false when the widget or any ancestor is disabled
    void setMouseTransparent(bool transparent) { mouseTransparent_ = transparent; }  // children still get clicks
    bool hasFocus() const;
    bool isHovered() const;
    bool isPressed() const;
    void focus();
    void bringToFront();

    virtual bool isFocusable() const { return false; }
    virtual bool raisesOnClick() const { return false; }
    virtual float preferredHeight() const { return size_.y; }  // used by layout containers (Column)

    // --- called by Gui
    void layout(sf::Vector2f parentSize);
    void update(float dt);
    void draw(const DrawContext& ctx) const;
    Widget* hitTest(sf::Vector2f global);
    void collectFocusable(std::vector<Widget*>& out);

    // --- behaviour hooks; `local` is relative to the widget's top-left corner
    virtual void onLayout(sf::Vector2f parentSize) {}
    virtual void onUpdate(float dt) {}
    virtual void onDraw(const DrawContext& ctx) const {}
    virtual void onMousePress(sf::Vector2f local, sf::Mouse::Button button) {}
    virtual void onMouseDrag(sf::Vector2f local) {}
    virtual void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) {}
    virtual bool onMouseWheel(float delta) { return false; }
    virtual bool onKey(const sf::Event::KeyPressed& key) { return false; }
    virtual bool onText(char32_t unicode) { return false; }
    virtual void onFocusChanged(bool focused) {}

private:
    friend class Gui;
    void setGui(Gui* gui);

    std::string id_;
    Widget* parent_ = nullptr;
    Gui* gui_ = nullptr;
    sf::Vector2f position_;
    sf::Vector2f size_;
    std::optional<std::pair<Anchor, sf::Vector2f>> anchor_;
    bool fillParent_ = false;
    bool visible_ = true;
    bool enabled_ = true;
    bool mouseTransparent_ = false;
    std::vector<std::unique_ptr<Widget>> children_;
};

}  // namespace g2d::gui
