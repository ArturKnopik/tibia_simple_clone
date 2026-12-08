#include <SFML/Window/Clipboard.hpp>
#include <algorithm>
#include <cmath>

#include "Gui/Gui.h"
#include "Gui/Widgets.h"

namespace g2d::gui {

namespace {

constexpr float INNER_PAD = 5.f;
constexpr float BLINK_PERIOD = 1.f;
constexpr float BLINK_ON = 0.6f;

bool isPrintable(char32_t c) {
    return c >= 32 && c < 127;
}

bool isPasteKey(const sf::Event::KeyPressed& k) {
    return (k.control && k.code == sf::Keyboard::Key::V) || (k.shift && k.code == sf::Keyboard::Key::Insert);
}

std::string trimSpaces(const std::string& text) {
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// First line of the clipboard as printable ASCII (tabs become spaces).
std::string clipboardLine(bool trim) {
    std::string text;
    for (char32_t c : sf::Clipboard::getString().toUtf32()) {
        if (c == U'\r' || c == U'\n') {
            break;
        }
        if (c == U'\t') {
            c = U' ';
        }
        if (isPrintable(c)) {
            text.push_back(char(c));
        }
    }
    return trim ? trimSpaces(text) : text;
}

}  // namespace

// ------------------------------------------------------------------ editing

void TextBox::setText(std::string text) {
    if (text.size() > maxLength_) {
        text.resize(maxLength_);
    }
    text_ = std::move(text);
    caret_ = text_.size();
    scroll_ = 0;
    changed();
}

void TextBox::setMaxLength(size_t length) {
    maxLength_ = length;
    if (text_.size() > length) {
        setText(text_);
    }
}

std::string TextBox::displayText() const {
    return password_ ? std::string(text_.size(), '*') : text_;
}

void TextBox::changed() {
    if (onChange) {
        onChange(*this);
    }
}

void TextBox::insert(std::string_view text) {
    const size_t room = maxLength_ > text_.size() ? maxLength_ - text_.size() : 0;
    const size_t count = std::min(room, text.size());
    if (count == 0) {
        return;
    }
    text_.insert(caret_, text.substr(0, count));
    caret_ += count;
    changed();
}

void TextBox::eraseAt(size_t pos) {
    if (pos >= text_.size()) {
        return;
    }
    text_.erase(pos, 1);
    changed();
}

void TextBox::paste() {
    insert(clipboardLine(trimPaste_));
}

// ------------------------------------------------------------------ keyboard

bool TextBox::onText(char32_t unicode) {
    if (isPrintable(unicode)) {
        insert(std::string(1, char(unicode)));
    }
    return true;
}

bool TextBox::onKey(const sf::Event::KeyPressed& key) {
    using K = sf::Keyboard::Key;
    if (isPasteKey(key)) {
        paste();
        return true;
    }
    if (key.code == K::Enter) {
        if (onSubmit) {
            onSubmit(*this);
        }
        return true;
    }
    if (key.code == K::Escape) {
        if (!onEscape) {
            return false;
        }
        onEscape(*this);
        return true;
    }
    if (!moveCaret(key.code)) {
        editKey(key.code);
    }
    return true;  // a focused text box swallows every other key (no game hotkeys while typing)
}

bool TextBox::moveCaret(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    switch (key) {
        case K::Left:
            caret_ = caret_ > 0 ? caret_ - 1 : 0;
            return true;
        case K::Right:
            caret_ = std::min(text_.size(), caret_ + 1);
            return true;
        case K::Home:
            caret_ = 0;
            return true;
        case K::End:
            caret_ = text_.size();
            return true;
        default:
            return false;
    }
}

bool TextBox::editKey(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    if (key == K::Backspace && caret_ > 0) {
        --caret_;
        eraseAt(caret_);
        return true;
    }
    if (key == K::Delete) {
        eraseAt(caret_);
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ mouse

size_t TextBox::caretFromX(float x) const {
    if (!gui()) {
        return text_.size();
    }
    const Theme& th = gui()->theme();
    const std::string shown = displayText();
    size_t best = scroll_;
    float bestDistance = 1e9f;
    for (size_t i = scroll_; i <= shown.size(); ++i) {
        const float d = std::abs(textWidth(th, std::string_view(shown).substr(scroll_, i - scroll_), th.textSize) - x);
        if (d < bestDistance) {
            best = i;
            bestDistance = d;
        }
    }
    return best;
}

void TextBox::onMousePress(sf::Vector2f local, sf::Mouse::Button button) {
    if (button == sf::Mouse::Button::Left) {
        caret_ = caretFromX(local.x - INNER_PAD);
    }
}

// ------------------------------------------------------------------ drawing

// Keeps the caret inside the box by moving the first visible character.
void TextBox::scrollToCaret(const Theme& theme, const std::string& shown, float width) const {
    scroll_ = std::min(scroll_, caret_);
    const std::string_view view(shown);
    while (scroll_ < caret_ && textWidth(theme, view.substr(scroll_, caret_ - scroll_), theme.textSize) > width) {
        ++scroll_;
    }
}

size_t TextBox::visibleEnd(const Theme& theme, const std::string& shown, float width) const {
    const std::string_view view(shown);
    size_t end = shown.size();
    while (end > scroll_ && textWidth(theme, view.substr(scroll_, end - scroll_), theme.textSize) > width) {
        --end;
    }
    return end;
}

void TextBox::drawCaret(const DrawContext& ctx, const std::string& shown, sf::Vector2f origin) const {
    if (!hasFocus() || std::fmod(ctx.time, BLINK_PERIOD) > BLINK_ON) {
        return;
    }
    const Theme& th = ctx.theme;
    const float x = textWidth(th, std::string_view(shown).substr(scroll_, caret_ - scroll_), th.textSize);
    const float h = lineHeight(th, th.textSize);
    fillRect(ctx.target, {{origin.x + x, origin.y + 2.f}, {1.f, h - 4.f}}, th.accent);
}

void TextBox::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    const sf::Color border = hasFocus() ? th.accent : th.dark;
    drawBevel(ctx.target, r, th.input, border, hasFocus() ? th.accent : th.light);

    const float width = r.size.x - 2.f * INNER_PAD;
    const sf::Vector2f origin(r.position.x + INNER_PAD, r.position.y + (r.size.y - lineHeight(th, th.textSize)) / 2.f);
    if (text_.empty() && !hasFocus()) {
        drawString(ctx.target, th, placeholder_, origin, th.textSize, th.placeholder);
        return;
    }
    const std::string shown = displayText();
    scrollToCaret(th, shown, width);
    const size_t end = visibleEnd(th, shown, width);
    const sf::Color color = isEnabled() ? th.text : th.textDisabled;
    drawString(ctx.target, th, std::string_view(shown).substr(scroll_, end - scroll_), origin, th.textSize, color);
    drawCaret(ctx, shown, origin);
}

}  // namespace g2d::gui
