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

bool isPrintable(char32_t c) { return c >= 32 && c < 127; }

bool isPasteKey(const sf::Event::KeyPressed& k)
{
	return (k.control && k.code == sf::Keyboard::Key::V) || (k.shift && k.code == sf::Keyboard::Key::Insert);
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

void TextBox::eraseAt(size_t pos)
{
	if (pos >= m_text.size()) {
		return;
	}
	m_text.erase(pos, 1);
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
	const Theme& th = gui()->theme();
	const std::string shown = displayText();
	size_t best = m_scroll;
	float bestDistance = 1e9f;
	for (size_t i = m_scroll; i <= shown.size(); ++i) {
		const float d =
		    std::abs(textWidth(th, std::string_view(shown).substr(m_scroll, i - m_scroll), th.textSize) - x);
		if (d < bestDistance) {
			best = i;
			bestDistance = d;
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

void TextBox::drawCaret(const DrawContext& ctx, const std::string& shown, sf::Vector2f origin) const
{
	if (!hasFocus() || std::fmod(ctx.time, BLINK_PERIOD) > BLINK_ON) {
		return;
	}
	const Theme& th = ctx.theme;
	const float x = textWidth(th, std::string_view(shown).substr(m_scroll, m_caret - m_scroll), th.textSize);
	const float h = lineHeight(th, th.textSize);
	fillRect(ctx.target, {{origin.x + x, origin.y + 2.f}, {1.f, h - 4.f}}, th.accent);
}

void TextBox::onDraw(const DrawContext& ctx) const
{
	const Theme& th = ctx.theme;
	const sf::FloatRect r = globalBounds();
	const sf::Color border = hasFocus() ? th.accent : th.dark;
	drawBevel(ctx.target, r, th.input, border, hasFocus() ? th.accent : th.light);

	const float width = r.size.x - 2.f * INNER_PAD;
	const sf::Vector2f origin(r.position.x + INNER_PAD, r.position.y + (r.size.y - lineHeight(th, th.textSize)) / 2.f);
	if (m_text.empty() && !hasFocus()) {
		drawString(ctx.target, th, m_placeholder, origin, th.textSize, th.placeholder);
		return;
	}
	const std::string shown = displayText();
	scrollToCaret(th, shown, width);
	const size_t end = visibleEnd(th, shown, width);
	const sf::Color color = isEnabled() ? th.text : th.textDisabled;
	drawString(ctx.target, th, std::string_view(shown).substr(m_scroll, end - m_scroll), origin, th.textSize, color);
	drawCaret(ctx, shown, origin);
}

} // namespace g2d::gui
