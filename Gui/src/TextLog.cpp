#include <algorithm>

#include "Gui/Widgets.h"

namespace g2d::gui {

namespace {

constexpr float INNER_PAD = 4.f;
constexpr int WHEEL_LINES = 3;

// Breaks a too long word into pieces that fit `width`.
void breakWord(const Theme& theme, std::string_view word, float width, std::vector<std::string>& rows) {
    std::string piece;
    for (char c : word) {
        if (!piece.empty() && textWidth(theme, piece + c, theme.textSize) > width) {
            rows.push_back(piece);
            piece.clear();
        }
        piece.push_back(c);
    }
    if (!piece.empty()) {
        rows.push_back(piece);
    }
}

// Greedy word wrap; always returns at least one row.
std::vector<std::string> wrapText(const Theme& theme, const std::string& text, float width) {
    std::vector<std::string> rows;
    std::string current;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t space = std::min(text.find(' ', pos), text.size());
        const std::string word = text.substr(pos, space - pos);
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
        pos = space + 1;
    }
    rows.push_back(current);
    return rows;
}

}  // namespace

void TextLog::addLine(std::string text, sf::Color color) {
    lines_.push_back({std::move(text), color});
    while (lines_.size() > maxLines_) {
        lines_.pop_front();
    }
    if (scroll_ > 0) {
        scroll_ = std::min(scroll_ + 1, int(lines_.size()) - 1);  // keep the viewed lines in place
    }
}

void TextLog::clear() {
    lines_.clear();
    scroll_ = 0;
}

void TextLog::setMaxLines(size_t count) {
    maxLines_ = std::max<size_t>(1, count);
    while (lines_.size() > maxLines_) {
        lines_.pop_front();
    }
}

bool TextLog::onMouseWheel(float delta) {
    const int maxScroll = std::max(0, int(lines_.size()) - 1);
    scroll_ = std::clamp(scroll_ + (delta > 0 ? WHEEL_LINES : -WHEEL_LINES), 0, maxScroll);
    return true;
}

// Wrapped rows ending at the current scroll position, oldest first.
std::vector<TextLog::Row> TextLog::visibleRows(const Theme& theme, size_t maxRows) const {
    std::vector<Row> rows;
    const float width = size().x - 2.f * INNER_PAD;
    const int last = int(lines_.size()) - 1 - scroll_;
    for (int i = last; i >= 0 && rows.size() < maxRows; --i) {
        const auto wrapped = wrapText(theme, lines_[size_t(i)].text, width);
        for (auto it = wrapped.rbegin(); it != wrapped.rend() && rows.size() < maxRows; ++it) {
            rows.push_back({*it, lines_[size_t(i)].color});
        }
    }
    std::reverse(rows.begin(), rows.end());
    return rows;
}

void TextLog::onDraw(const DrawContext& ctx) const {
    const Theme& th = ctx.theme;
    const sf::FloatRect r = globalBounds();
    drawBevel(ctx.target, r, th.input, th.dark, th.light);
    const float rowHeight = lineHeight(th, th.textSize) + 1.f;
    const size_t maxRows = size_t(std::max(0.f, (r.size.y - 2.f * INNER_PAD) / rowHeight));
    const auto rows = visibleRows(th, maxRows);
    float y = r.position.y + r.size.y - INNER_PAD - rowHeight * float(rows.size());
    for (const Row& row : rows) {
        drawString(ctx.target, th, row.text, {r.position.x + INNER_PAD, y}, th.textSize, row.color);
        y += rowHeight;
    }
    if (scroll_ > 0) {
        drawStringIn(ctx.target, th, "[scrolled]", {{r.position.x, r.position.y + 2.f}, {r.size.x - INNER_PAD, 0.f}}, th.textSize - 3,
                     th.textDisabled, Align::Right);
    }
}

}  // namespace g2d::gui
