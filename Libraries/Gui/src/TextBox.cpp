#include "Gui/TextBox.h"

#include "Gui/Draw.h"
#include "Gui/Gui.h"

#include <SFML/Window/Clipboard.hpp>
#include <algorithm>
#include <cmath>

namespace g2d::gui {

namespace {

constexpr float INNER_PAD = 5.f;
constexpr float BLINK_PERIOD = 1.f;
constexpr float BLINK_ON = 0.6f;

bool isPrintable(char32_t character) { return character >= 32 && character < 127; }

bool isPasteKey(const sf::Event::KeyPressed& keyPress)
{
	return (keyPress.control && keyPress.code == sf::Keyboard::Key::V) ||
	       (keyPress.shift && keyPress.code == sf::Keyboard::Key::Insert);
}

std::string trimSpaces(const std::string& text)
{
	const auto first = text.find_first_not_of(' ');
	if (first == std::string::npos) {
		return {};
	}
	return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// First line of the clipboard as printable ASCII (tabs become spaces).
std::string clipboardLine(bool trim)
{
	std::string text;
	for (char32_t character : sf::Clipboard::getString().toUtf32()) {
		if (character == U'\r' || character == U'\n') {
			break;
		}
		if (character == U'\t') {
			character = U' ';
		}
		if (isPrintable(character)) {
			text.push_back(char(character));
		}
	}
	return trim ? trimSpaces(text) : text;
}

} // namespace

// ------------------------------------------------------------------ editing

void TextBox::setText(std::string text)
{
	if (text.size() > m_maxLength) {
		text.resize(m_maxLength);
	}
	m_text = std::move(text);
	m_caret = m_text.size();
	m_scroll = 0;
	changed();
}

void TextBox::setMaxLength(size_t length)
{
	m_maxLength = length;
	if (m_text.size() > length) {
		setText(m_text);
	}
}

std::string TextBox::displayText() const { return m_password ? std::string(m_text.size(), '*') : m_text; }

void TextBox::changed()
{
	if (onChange) {
		onChange(*this);
	}
}

void TextBox::insert(std::string_view text)
{
	const size_t room = m_maxLength > m_text.size() ? m_maxLength - m_text.size() : 0;
	const size_t count = std::min(room, text.size());
	if (count == 0) {
		return;
	}
	m_text.insert(m_caret, text.substr(0, count));
	m_caret += count;
	changed();
}

void TextBox::eraseAt(size_t position)
{
	if (position >= m_text.size()) {
		return;
	}
	m_text.erase(position, 1);
	changed();
}

void TextBox::paste() { insert(clipboardLine(m_trimPaste)); }

// ------------------------------------------------------------------ keyboard

bool TextBox::onText(char32_t unicode)
{
	if (isPrintable(unicode)) {
		insert(std::string(1, char(unicode)));
	}
	return true;
}

bool TextBox::onKey(const sf::Event::KeyPressed& key)
{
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
	return true; // a focused text box swallows every other key (no game hotkeys while typing)
}

bool TextBox::moveCaret(sf::Keyboard::Key key)
{
	using K = sf::Keyboard::Key;
	switch (key) {
		case K::Left:
			m_caret = m_caret > 0 ? m_caret - 1 : 0;
			return true;
		case K::Right:
			m_caret = std::min(m_text.size(), m_caret + 1);
			return true;
		case K::Home:
			m_caret = 0;
			return true;
		case K::End:
			m_caret = m_text.size();
			return true;
		default:
			return false;
	}
}

bool TextBox::editKey(sf::Keyboard::Key key)
{
	using K = sf::Keyboard::Key;
	if (key == K::Backspace && m_caret > 0) {
		--m_caret;
		eraseAt(m_caret);
		return true;
	}
	if (key == K::Delete) {
		eraseAt(m_caret);
		return true;
	}
	return false;
}

// ------------------------------------------------------------------ mouse

size_t TextBox::caretFromX(float x) const
{
	if (!gui()) {
		return m_text.size();
	}
	const Theme& theme = gui()->theme();
	const std::string shown = displayText();
	size_t best = m_scroll;
	float bestDistance = 1e9f;
	for (size_t i = m_scroll; i <= shown.size(); ++i) {
		const float distance =
		    std::abs(textWidth(theme, std::string_view(shown).substr(m_scroll, i - m_scroll), theme.textSize) - x);
		if (distance < bestDistance) {
			best = i;
			bestDistance = distance;
		}
	}
	return best;
}

void TextBox::onMousePress(sf::Vector2f local, sf::Mouse::Button button)
{
	if (button == sf::Mouse::Button::Left) {
		m_caret = caretFromX(local.x - INNER_PAD);
	}
}

// ------------------------------------------------------------------ drawing

// Keeps the caret inside the box by moving the first visible character.
void TextBox::scrollToCaret(const Theme& theme, const std::string& shown, float width) const
{
	m_scroll = std::min(m_scroll, m_caret);
	const std::string_view view(shown);
	while (m_scroll < m_caret && textWidth(theme, view.substr(m_scroll, m_caret - m_scroll), theme.textSize) > width) {
		++m_scroll;
	}
}

size_t TextBox::visibleEnd(const Theme& theme, const std::string& shown, float width) const
{
	const std::string_view view(shown);
	size_t end = shown.size();
	while (end > m_scroll && textWidth(theme, view.substr(m_scroll, end - m_scroll), theme.textSize) > width) {
		--end;
	}
	return end;
}

void TextBox::drawCaret(const DrawContext& context, const std::string& shown, sf::Vector2f origin) const
{
	if (!hasFocus() || std::fmod(context.time, BLINK_PERIOD) > BLINK_ON) {
		return;
	}
	const Theme& theme = context.theme;
	const float x = textWidth(theme, std::string_view(shown).substr(m_scroll, m_caret - m_scroll), theme.textSize);
	const float height = lineHeight(theme, theme.textSize);
	fillRect(context.target, {{origin.x + x, origin.y + 2.f}, {1.f, height - 4.f}}, theme.accent);
}

void TextBox::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	const sf::Color border = hasFocus() ? theme.accent : theme.dark;
	drawBevel(context.target, rectangle, theme.input, border, hasFocus() ? theme.accent : theme.light);

	const float width = rectangle.size.x - 2.f * INNER_PAD;
	const sf::Vector2f origin(rectangle.position.x + INNER_PAD,
	                          rectangle.position.y + (rectangle.size.y - lineHeight(theme, theme.textSize)) / 2.f);
	if (m_text.empty() && !hasFocus()) {
		drawString(context.target, theme, m_placeholder, origin, theme.textSize, theme.placeholder);
		return;
	}
	const std::string shown = displayText();
	scrollToCaret(theme, shown, width);
	const size_t end = visibleEnd(theme, shown, width);
	const sf::Color color = isEnabled() ? theme.text : theme.textDisabled;
	drawString(context.target, theme, std::string_view(shown).substr(m_scroll, end - m_scroll), origin, theme.textSize,
	           color);
	drawCaret(context, shown, origin);
}

} // namespace g2d::gui
