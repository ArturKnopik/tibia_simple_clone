#pragma once
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Gui/Draw.h"
#include "Gui/Widget.h"

namespace g2d::gui {

// Static text. Mouse-transparent, so clicks go to whatever is below.
class Label : public Widget {
public:
    explicit Label(std::string text = {}, Align align = Align::Left);
    void setText(std::string text) { text_ = std::move(text); }
    const std::string& text() const { return text_; }
    void setColor(std::optional<sf::Color> color) { color_ = color; }  // nullopt: theme text colour
    void setTextSize(unsigned size) { textSize_ = size; }              // 0: theme size
    void setAlign(Align align) { align_ = align; }
    void onDraw(const DrawContext& ctx) const override;

private:
    std::string text_;
    Align align_;
    std::optional<sf::Color> color_;
    unsigned textSize_ = 0;
};

enum class PanelStyle { Raised, Sunken, Flat, None };

// Background box; also a plain container for other widgets.
class Panel : public Widget {
public:
    explicit Panel(PanelStyle style = PanelStyle::Raised) : style_(style) {}
    void setStyle(PanelStyle style) { style_ = style; }
    void setColor(std::optional<sf::Color> color) { color_ = color; }
    void onDraw(const DrawContext& ctx) const override;

private:
    PanelStyle style_;
    std::optional<sf::Color> color_;
};

// Push button; `onClick` fires when the left button is released over it.
class Button : public Widget {
public:
    explicit Button(std::string text = {}, std::function<void()> onClick = {});
    std::function<void()> onClick;
    void setText(std::string text) { text_ = std::move(text); }
    const std::string& text() const { return text_; }
    void onDraw(const DrawContext& ctx) const override;
    void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
    sf::Color fillColor(const Theme& theme) const;
    std::string text_;
};

// Single-line ASCII text input with a caret, clipboard paste and an optional password mask.
class TextBox : public Widget {
public:
    TextBox() = default;
    std::function<void(TextBox&)> onSubmit;  // Enter
    std::function<void(TextBox&)> onEscape;  // Escape; without a handler the key is not consumed
    std::function<void(TextBox&)> onChange;

    void setText(std::string text);  // caret moves to the end
    const std::string& text() const { return text_; }
    void clear() { setText({}); }
    void setPlaceholder(std::string text) { placeholder_ = std::move(text); }
    void setPassword(bool password) { password_ = password; }
    void setMaxLength(size_t length);
    void setTrimPaste(bool trim) { trimPaste_ = trim; }  // drop surrounding spaces of pasted text
    size_t caret() const { return caret_; }
    std::string displayText() const;  // the text as shown (masked for passwords)

    bool isFocusable() const override { return true; }
    void onDraw(const DrawContext& ctx) const override;
    void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
    bool onKey(const sf::Event::KeyPressed& key) override;
    bool onText(char32_t unicode) override;

private:
    bool moveCaret(sf::Keyboard::Key key);
    bool editKey(sf::Keyboard::Key key);
    void insert(std::string_view text);
    void eraseAt(size_t pos);
    void paste();
    void changed();
    void scrollToCaret(const Theme& theme, const std::string& shown, float width) const;
    size_t visibleEnd(const Theme& theme, const std::string& shown, float width) const;
    size_t caretFromX(float x) const;
    void drawCaret(const DrawContext& ctx, const std::string& shown, sf::Vector2f origin) const;

    std::string text_;
    std::string placeholder_;
    size_t caret_ = 0;
    size_t maxLength_ = 256;
    bool password_ = false;
    bool trimPaste_ = false;
    mutable size_t scroll_ = 0;  // first visible character
};

// Check box with a text on its right; `onChange` fires when the user toggles it.
class CheckBox : public Widget {
public:
    explicit CheckBox(std::string text = {}, bool checked = false);
    std::function<void(bool)> onChange;
    void setChecked(bool checked) { checked_ = checked; }  // no callback
    bool isChecked() const { return checked_; }
    void setText(std::string text) { text_ = std::move(text); }
    void onDraw(const DrawContext& ctx) const override;
    void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
    std::string text_;
    bool checked_;
};

// Horizontal slider for a value in [min, max] snapped to `step`. Drag or click the track, or use the wheel.
// The formatted value is shown right of the track.
class Slider : public Widget {
public:
    static constexpr float VALUE_WIDTH = 56.f;

    Slider(float min, float max, float step, float value);
    std::function<void(float)> onChange;
    std::function<std::string(float)> format;  // default: the number with up to 2 decimals
    void setValue(float value);                // clamped and snapped, no callback
    float value() const { return value_; }
    void onDraw(const DrawContext& ctx) const override;
    void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
    void onMouseDrag(sf::Vector2f local) override;
    bool onMouseWheel(float delta) override;

private:
    float snap(float value) const;
    float trackWidth() const { return size().x - VALUE_WIDTH; }
    void setFromX(float x);
    void userSet(float value);
    std::string valueText() const;

    float min_, max_, step_, value_;
};

// Stacks its visible children top to bottom, stretches them to its width and takes the height of the content.
class Column : public Widget {
public:
    explicit Column(float spacing = 4.f, float padding = 0.f);
    float preferredHeight() const override;
    void onLayout(sf::Vector2f parentSize) override;

private:
    float spacing_;
    float padding_;
};

// A text on the left and a slider on the right (settings rows).
class LabeledSlider : public Widget {
public:
    static constexpr float ROW_HEIGHT = 22.f;

    LabeledSlider(std::string text, float min, float max, float step, float value, float labelWidth = 130.f);
    Slider& slider() { return *slider_; }
    void onLayout(sf::Vector2f parentSize) override;

private:
    Label* label_;
    Slider* slider_;
    float labelWidth_;
};

// Horizontal bar showing a 0..1 value with an optional centred caption.
class ProgressBar : public Widget {
public:
    explicit ProgressBar(sf::Color fill = sf::Color(190, 30, 30));
    void setValue(float value);
    float value() const { return value_; }
    void setFillColor(sf::Color color) { fill_ = color; }
    void setText(std::string text) { text_ = std::move(text); }
    void onDraw(const DrawContext& ctx) const override;

private:
    float value_ = 0.f;
    sf::Color fill_;
    std::string text_;
};

// Scrollable list of coloured, word-wrapped lines (chat, server log). Newest line at the bottom.
class TextLog : public Widget {
public:
    struct Line {
        std::string text;
        sf::Color color;
    };
    void addLine(std::string text, sf::Color color);
    void clear();
    void setMaxLines(size_t count);
    const std::deque<Line>& lines() const { return lines_; }
    int scroll() const { return scroll_; }  // lines scrolled back from the newest
    bool onMouseWheel(float delta) override;
    void onDraw(const DrawContext& ctx) const override;

private:
    struct Row {
        std::string text;
        sf::Color color;
    };
    std::vector<Row> visibleRows(const Theme& theme, size_t maxRows) const;

    std::deque<Line> lines_;
    size_t maxLines_ = 200;
    int scroll_ = 0;
};

// Movable frame with a title bar and an optional close button. Children are placed below the title bar.
class Window : public Widget {
public:
    static constexpr float TITLE_HEIGHT = 20.f;

    explicit Window(std::string title = {}, bool closable = false);
    std::function<void()> onClose;
    void setTitle(std::string title) { title_ = std::move(title); }
    const std::string& title() const { return title_; }
    void setDraggable(bool draggable) { draggable_ = draggable; }
    bool raisesOnClick() const override { return true; }

    void onLayout(sf::Vector2f parentSize) override;
    void onDraw(const DrawContext& ctx) const override;
    void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
    void onMouseDrag(sf::Vector2f local) override;
    void onMouseRelease(sf::Vector2f local, sf::Mouse::Button button, bool inside) override;

private:
    sf::Vector2f clampToParent(sf::Vector2f pos, sf::Vector2f parentSize) const;

    std::string title_;
    bool draggable_ = true;
    bool dragging_ = false;
    sf::Vector2f grab_;
};

}  // namespace g2d::gui
