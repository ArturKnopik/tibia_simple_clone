#pragma once
#include "Gui/Widget.h"

#include <functional>
#include <string>
#include <string_view>

namespace g2d::gui {

// Single-line ASCII text input with a caret, clipboard paste and an optional password mask.
class TextBox : public Widget
{
public:
	TextBox() = default;
	std::function<void(TextBox&)> onSubmit; // Enter
	std::function<void(TextBox&)> onEscape; // Escape; without a handler the key is not consumed
	std::function<void(TextBox&)> onChange;

	void setText(std::string text); // caret moves to the end
	const std::string& text() const { return m_text; }
	void clear() { setText({}); }
	void setPlaceholder(std::string text) { m_placeholder = std::move(text); }
	void setPassword(bool password) { m_password = password; }
	void setMaxLength(size_t length);
	void setTrimPaste(bool trim) { m_trimPaste = trim; } // drop surrounding spaces of pasted text
	size_t caret() const { return m_caret; }
	std::string displayText() const; // the text as shown (masked for passwords)

	bool isFocusable() const override { return true; }
	void onDraw(const DrawContext& context) const override;
	void onMousePress(sf::Vector2f local, sf::Mouse::Button button) override;
	bool onKey(const sf::Event::KeyPressed& key) override;
	bool onText(char32_t unicode) override;

private:
	bool moveCaret(sf::Keyboard::Key key);
	bool editKey(sf::Keyboard::Key key);
	void insert(std::string_view text);
	void eraseAt(size_t position);
	void paste();
	void changed();
	void scrollToCaret(const Theme& theme, const std::string& shown, float width) const;
	size_t visibleEnd(const Theme& theme, const std::string& shown, float width) const;
	size_t caretFromX(float x) const;
	void drawCaret(const DrawContext& context, const std::string& shown, sf::Vector2f origin) const;

	std::string m_text;
	std::string m_placeholder;
	size_t m_caret = 0;
	size_t m_maxLength = 256;
	bool m_password = false;
	bool m_trimPaste = false;
	mutable size_t m_scroll = 0; // first visible character
};

} // namespace g2d::gui
