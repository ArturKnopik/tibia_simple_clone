#pragma once
#include "AssetCreator/AssetDraft.h"

namespace g2d {

// Part of the selection rectangle the pointer grabbed.
enum class SelectionHandle
{
	None,
	Create, // outside the rectangle: drag a new one
	Move,   // inside: move it
	Left,
	Right,
	Top,
	Bottom,
	TopLeft,
	TopRight,
	BottomLeft,
	BottomRight,
};

// Mouse editing of a selection rectangle in image pixels, independent of the UI: the editor converts the
// pointer to image coordinates and hands them in. Positions snap to multiples of `snap` (1 = every pixel).
class SelectionTool
{
public:
	// Handle under the pointer; `handleRadius` is the grab distance around the edges, in image pixels.
	static SelectionHandle hitTest(const PixelRect& rect, float pointerX, float pointerY, float handleRadius);

	void begin(const PixelRect& rect, float pointerX, float pointerY, float handleRadius);
	// The rectangle for the current pointer position (never smaller than one snap step).
	PixelRect drag(float pointerX, float pointerY, int snap) const;
	void end() { m_handle = SelectionHandle::None; }

	bool active() const { return m_handle != SelectionHandle::None; }
	SelectionHandle handle() const { return m_handle; }

private:
	SelectionHandle m_handle = SelectionHandle::None;
	PixelRect m_startRect;
	float m_startX = 0.f;
	float m_startY = 0.f;
};

// Moves and shrinks the rectangle until it lies inside the image (keeps at least 1x1).
PixelRect clampToImage(const PixelRect& rect, int imageWidth, int imageHeight);

} // namespace g2d
