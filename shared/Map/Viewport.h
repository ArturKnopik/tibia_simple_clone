#pragma once
#include "Core/Position.h"

#include <cstdlib>

namespace g2d {

// Client view area in tiles around the player (18x14 sent, 15x11 shown).
constexpr int VIEW_LEFT = 8;
constexpr int VIEW_RIGHT = 9;
constexpr int VIEW_TOP = 6;
constexpr int VIEW_BOTTOM = 7;
constexpr int VIEW_WIDTH = VIEW_LEFT + VIEW_RIGHT + 1;  // 18
constexpr int VIEW_HEIGHT = VIEW_TOP + VIEW_BOTTOM + 1; // 14
constexpr int VISIBLE_WIDTH = 15;
constexpr int VISIBLE_HEIGHT = 11;

struct FloorRange
{
	int start, end, step; // iterate: for (z = start; ; z += step) { ...; if (z == end) break; }
};

// Floors sent to a viewer standing at z. Surface viewers see all floors above ground,
// underground viewers see two floors up and down.
inline FloorRange visibleFloors(int z)
{
	if (z > SURFACE_Z) {
		return {z - 2, std::min(MAX_Z, z + 2), 1};
	}
	return {SURFACE_Z, 0, -1};
}

template <class F>
void forEachVisibleFloor(int z, F&& visit)
{
	FloorRange range = visibleFloors(z);
	for (int floor = range.start;; floor += range.step) {
		visit(floor);
		if (floor == range.end) {
			break;
		}
	}
}

// Perspective: a floor dz levels above is drawn shifted by dz tiles to the top-left,
// so the area sent for floor nz is offset by (viewerZ - nz).
inline bool canSee(const Position& viewer, const Position& position)
{
	if (viewer.z <= SURFACE_Z) {
		if (position.z > SURFACE_Z) {
			return false;
		}
	} else if (std::abs(int(viewer.z) - int(position.z)) > 2) {
		return false;
	}
	const int floorOffset = int(viewer.z) - int(position.z);
	return int(position.x) >= int(viewer.x) - VIEW_LEFT + floorOffset &&
	       int(position.x) <= int(viewer.x) + VIEW_RIGHT + floorOffset &&
	       int(position.y) >= int(viewer.y) - VIEW_TOP + floorOffset &&
	       int(position.y) <= int(viewer.y) + VIEW_BOTTOM + floorOffset;
}

// Visits every position of a viewer-relative area (base x0,y0 at viewer floor z, size w x h)
// across all visible floors, in deterministic order: floor, then x, then y.
// Coordinates may be out of range (negative); callback receives ints.
template <class F>
void forEachAreaPosition(int originX, int originY, int floor, int areaWidth, int areaHeight, F&& visit)
{
	forEachVisibleFloor(floor, [&](int tileFloor) {
		const int floorOffset = floor - tileFloor;
		for (int i = 0; i < areaWidth; ++i) {
			for (int j = 0; j < areaHeight; ++j) {
				visit(originX + i + floorOffset, originY + j + floorOffset, tileFloor);
			}
		}
	});
}

} // namespace g2d
