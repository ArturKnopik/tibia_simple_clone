#pragma once
#include "Gui/Widget.h"

#include <deque>
#include <string>
#include <vector>

namespace g2d::gui {

// Scrollable list of coloured, word-wrapped lines (chat, server log). Newest line at the bottom.
class TextLog : public Widget
{
public:
	struct Line
	{
		std::string text;
		sf::Color color;
	};
	void addLine(std::string text, sf::Color color);
	void clear();
	void setMaxLines(size_t count);
	const std::deque<Line>& lines() const { return m_lines; }
	int scroll() const { return m_scroll; } // lines scrolled back from the newest
	bool onMouseWheel(float delta) override;
	void onDraw(const DrawContext& context) const override;

private:
	struct Row
	{
		std::string text;
		sf::Color color;
	};
	std::vector<Row> visibleRows(const Theme& theme, size_t maxRows) const;

	std::deque<Line> m_lines;
	size_t m_maxLines = 200;
	int m_scroll = 0;
};

} // namespace g2d::gui
