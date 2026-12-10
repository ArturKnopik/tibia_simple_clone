#include "Gui/TextLog.h"

#include "Gui/Draw.h"

#include <algorithm>

namespace g2d::gui {

namespace {

constexpr float INNER_PAD = 4.f;
constexpr int WHEEL_LINES = 3;

// Breaks a too long word into pieces that fit `width`.
void breakWord(const Theme& theme, std::string_view word, float width, std::vector<std::string>& rows)
{
	std::string piece;
	for (char character : word) {
		if (!piece.empty() && textWidth(theme, piece + character, theme.textSize) > width) {
			rows.push_back(piece);
			piece.clear();
		}
		piece.push_back(character);
	}
	if (!piece.empty()) {
		rows.push_back(piece);
	}
}

// Greedy word wrap; always returns at least one row.
std::vector<std::string> wrapText(const Theme& theme, const std::string& text, float width)
{
	std::vector<std::string> rows;
	std::string current;
	size_t position = 0;
	while (position <= text.size()) {
		const size_t space = std::min(text.find(' ', position), text.size());
		const std::string word = text.substr(position, space - position);
		const std::string candidate = current.empty() ? word : current + ' ' + word;
		if (textWidth(theme, candidate, theme.textSize) <= width) {
			current = candidate;
		} else if (textWidth(theme, word, theme.textSize) <= width) {
			rows.push_back(current);
			current = word;
		} else {
			if (!current.empty()) {
				rows.push_back(current);
			}
			breakWord(theme, word, width, rows);
			current = rows.back();
			rows.pop_back();
		}
		position = space + 1;
	}
	rows.push_back(current);
	return rows;
}

} // namespace

void TextLog::addLine(std::string text, sf::Color color)
{
	m_lines.push_back({std::move(text), color});
	while (m_lines.size() > m_maxLines) {
		m_lines.pop_front();
	}
	if (m_scroll > 0) {
		m_scroll = std::min(m_scroll + 1, int(m_lines.size()) - 1); // keep the viewed lines in place
	}
}

void TextLog::clear()
{
	m_lines.clear();
	m_scroll = 0;
}

void TextLog::setMaxLines(size_t count)
{
	m_maxLines = std::max<size_t>(1, count);
	while (m_lines.size() > m_maxLines) {
		m_lines.pop_front();
	}
}

bool TextLog::onMouseWheel(float delta)
{
	const int maxScroll = std::max(0, int(m_lines.size()) - 1);
	m_scroll = std::clamp(m_scroll + (delta > 0 ? WHEEL_LINES : -WHEEL_LINES), 0, maxScroll);
	return true;
}

// Wrapped rows ending at the current scroll position, oldest first.
std::vector<TextLog::Row> TextLog::visibleRows(const Theme& theme, size_t maxRows) const
{
	std::vector<Row> rows;
	const float width = size().x - 2.f * INNER_PAD;
	const int last = int(m_lines.size()) - 1 - m_scroll;
	for (int i = last; i >= 0 && rows.size() < maxRows; --i) {
		const auto wrapped = wrapText(theme, m_lines[size_t(i)].text, width);
		for (auto reverseLine = wrapped.rbegin(); reverseLine != wrapped.rend() && rows.size() < maxRows;
		     ++reverseLine) {
			rows.push_back({*reverseLine, m_lines[size_t(i)].color});
		}
	}
	std::reverse(rows.begin(), rows.end());
	return rows;
}

void TextLog::onDraw(const DrawContext& context) const
{
	const Theme& theme = context.theme;
	const sf::FloatRect rectangle = globalBounds();
	drawBevel(context.target, rectangle, theme.input, theme.dark, theme.light);
	const float rowHeight = lineHeight(theme, theme.textSize) + 1.f;
	const size_t maxRows = size_t(std::max(0.f, (rectangle.size.y - 2.f * INNER_PAD) / rowHeight));
	const auto rows = visibleRows(theme, maxRows);
	float y = rectangle.position.y + rectangle.size.y - INNER_PAD - rowHeight * float(rows.size());
	for (const Row& row : rows) {
		drawString(context.target, theme, row.text, {rectangle.position.x + INNER_PAD, y}, theme.textSize, row.color);
		y += rowHeight;
	}
	if (m_scroll > 0) {
		drawStringIn(context.target, theme, "[scrolled]",
		             {{rectangle.position.x, rectangle.position.y + 2.f}, {rectangle.size.x - INNER_PAD, 0.f}},
		             theme.textSize - 3, theme.textDisabled, Align::Right);
	}
}

} // namespace g2d::gui
