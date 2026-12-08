#pragma once
#include <cstdlib>

#include "Core/Position.h"

namespace g2d {

// Client view area in tiles around the player (TFS: 18x14 sent, 15x11 shown).
constexpr int VIEW_LEFT = 8;
constexpr int VIEW_RIGHT = 9;
constexpr int VIEW_TOP = 6;
constexpr int VIEW_BOTTOM = 7;
constexpr int VIEW_W = VIEW_LEFT + VIEW_RIGHT + 1;  // 18
constexpr int VIEW_H = VIEW_TOP + VIEW_BOTTOM + 1;  // 14
constexpr int VISIBLE_W = 15;
constexpr int VISIBLE_H = 11;

struct FloorRange {
    int start, end, step;  // iterate: for (z = start; ; z += step) { ...; if (z == end) break; }
};

// Floors sent to a viewer standing at z. Surface viewers see all floors above ground,
// underground viewers see two floors up and down.
inline FloorRange visibleFloors(int z) {
    if (z > SURFACE_Z) {
        return {z - 2, std::min(MAX_Z, z + 2), 1};
    }
    return {SURFACE_Z, 0, -1};
}

template <class F>
void forEachVisibleFloor(int z, F&& f) {
    FloorRange r = visibleFloors(z);
    for (int nz = r.start;; nz += r.step) {
        f(nz);
        if (nz == r.end) {
            break;
        }
    }
}

// TFS perspective: a floor dz levels above is drawn shifted by dz tiles to the top-left,
// so the area sent for floor nz is offset by (viewerZ - nz).
inline bool canSee(const Position& viewer, const Position& p) {
    if (viewer.z <= SURFACE_Z) {
        if (p.z > SURFACE_Z) {
            return false;
        }
    } else if (std::abs(int(viewer.z) - int(p.z)) > 2) {
        return false;
    }
    const int off = int(viewer.z) - int(p.z);
    return int(p.x) >= int(viewer.x) - VIEW_LEFT + off && int(p.x) <= int(viewer.x) + VIEW_RIGHT + off &&
           int(p.y) >= int(viewer.y) - VIEW_TOP + off && int(p.y) <= int(viewer.y) + VIEW_BOTTOM + off;
}

// Visits every position of a viewer-relative area (base x0,y0 at viewer floor z, size w x h)
// across all visible floors, in deterministic order: floor, then x, then y.
// Coordinates may be out of range (negative); callback receives ints.
template <class F>
void forEachAreaPosition(int x0, int y0, int z, int w, int h, F&& f) {
    forEachVisibleFloor(z, [&](int nz) {
        const int off = z - nz;
        for (int i = 0; i < w; ++i) {
            for (int j = 0; j < h; ++j) {
                f(x0 + i + off, y0 + j + off, nz);
            }
        }
    });
}

}  // namespace g2d
