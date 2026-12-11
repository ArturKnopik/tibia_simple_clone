// Selection rectangle geometry of the Asset Creator preview: hit testing, moving, resizing, drawing a new one.
#include "AssetCreator/SelectionTool.h"

#include <cmath>

namespace g2d {

namespace {

int snapDown(float value, int snap) { return int(std::floor(value / float(snap))) * snap; }
int snapNearest(float value, int snap) { return int(std::lround(value / float(snap))) * snap; }
int snapUp(float value, int snap) { return int(std::ceil(value / float(snap))) * snap; }

// Moves one edge of [low, high) to `position`, keeping at least one snap step between the edges.
void moveLowEdge(int& low, int& high, int position, int snap) { low = std::min(position, high - snap); }
void moveHighEdge(int low, int& high, int position, int snap) { high = std::max(position, low + snap); }

} // namespace

SelectionHandle SelectionTool::hitTest(const PixelRect& rect, float pointerX, float pointerY, float handleRadius)
{
	const float left = float(rect.x), right = float(rect.right()), top = float(rect.y), bottom = float(rect.bottom());
	const bool insideX = pointerX >= left - handleRadius && pointerX <= right + handleRadius;
	const bool insideY = pointerY >= top - handleRadius && pointerY <= bottom + handleRadius;
	if (!insideX || !insideY) {
		return SelectionHandle::Create;
	}
	const bool nearLeft = std::abs(pointerX - left) <= handleRadius;
	const bool nearRight = !nearLeft && std::abs(pointerX - right) <= handleRadius;
	const bool nearTop = std::abs(pointerY - top) <= handleRadius;
	const bool nearBottom = !nearTop && std::abs(pointerY - bottom) <= handleRadius;
	if (nearTop && nearLeft) {
		return SelectionHandle::TopLeft;
	}
	if (nearTop && nearRight) {
		return SelectionHandle::TopRight;
	}
	if (nearBottom && nearLeft) {
		return SelectionHandle::BottomLeft;
	}
	if (nearBottom && nearRight) {
		return SelectionHandle::BottomRight;
	}
	if (nearLeft) {
		return SelectionHandle::Left;
	}
	if (nearRight) {
		return SelectionHandle::Right;
	}
	if (nearTop) {
		return SelectionHandle::Top;
	}
	if (nearBottom) {
		return SelectionHandle::Bottom;
	}
	return SelectionHandle::Move;
}

void SelectionTool::begin(const PixelRect& rect, float pointerX, float pointerY, float handleRadius)
{
	m_startRect = rect;
	m_startX = pointerX;
	m_startY = pointerY;
	m_handle = hitTest(rect, pointerX, pointerY, handleRadius);
}

PixelRect SelectionTool::drag(float pointerX, float pointerY, int snap) const
{
	snap = std::max(1, snap);
	PixelRect rect = m_startRect;
	if (m_handle == SelectionHandle::Create) {
		// the rectangle covers every snap cell between the press and the pointer
		const int left = snapDown(std::min(m_startX, pointerX), snap);
		const int top = snapDown(std::min(m_startY, pointerY), snap);
		const int right = std::max(snapUp(std::max(m_startX, pointerX), snap), left + snap);
		const int bottom = std::max(snapUp(std::max(m_startY, pointerY), snap), top + snap);
		return {left, top, right - left, bottom - top};
	}
	if (m_handle == SelectionHandle::Move) {
		rect.x = snapNearest(float(m_startRect.x) + pointerX - m_startX, snap);
		rect.y = snapNearest(float(m_startRect.y) + pointerY - m_startY, snap);
		return rect;
	}
	int left = rect.x, right = rect.right(), top = rect.y, bottom = rect.bottom();
	const int pointerColumn = snapNearest(pointerX, snap);
	const int pointerRow = snapNearest(pointerY, snap);
	switch (m_handle) {
	case SelectionHandle::Left:
	case SelectionHandle::TopLeft:
	case SelectionHandle::BottomLeft:
		moveLowEdge(left, right, pointerColumn, snap);
		break;
	case SelectionHandle::Right:
	case SelectionHandle::TopRight:
	case SelectionHandle::BottomRight:
		moveHighEdge(left, right, pointerColumn, snap);
		break;
	default:
		break;
	}
	switch (m_handle) {
	case SelectionHandle::Top:
	case SelectionHandle::TopLeft:
	case SelectionHandle::TopRight:
		moveLowEdge(top, bottom, pointerRow, snap);
		break;
	case SelectionHandle::Bottom:
	case SelectionHandle::BottomLeft:
	case SelectionHandle::BottomRight:
		moveHighEdge(top, bottom, pointerRow, snap);
		break;
	default:
		break;
	}
	return {left, top, right - left, bottom - top};
}

PixelRect clampToImage(const PixelRect& rect, int imageWidth, int imageHeight)
{
	PixelRect clamped = rect;
	clamped.width = std::clamp(clamped.width, 1, std::max(1, imageWidth));
	clamped.height = std::clamp(clamped.height, 1, std::max(1, imageHeight));
	clamped.x = std::clamp(clamped.x, 0, std::max(0, imageWidth - clamped.width));
	clamped.y = std::clamp(clamped.y, 0, std::max(0, imageHeight - clamped.height));
	return clamped;
}

} // namespace g2d
