#pragma once
#include "Core/Position.h"

#include <functional>
#include <vector>

namespace g2d {

struct PathOptions
{
	int maxNodes = 1200;  // expansion limit (keeps the cost per query bounded)
	int maxDistance = 24; // ignore tiles further than this from `from` (Chebyshev)
};

// A* over the 4-connected tile grid of one floor (all moves cost 1, Manhattan heuristic).
// `passable(p)` decides whether a tile may be entered; `isGoal(p)` ends the search.
// `heuristicTarget` guides the search (usually the creature being chased).
// Returns the directions to walk (empty when already at a goal or no path exists).
std::vector<Direction> findPath(const Position& from, const Position& heuristicTarget,
                                const std::function<bool(const Position&)>& isGoal,
                                const std::function<bool(const Position&)>& passable, PathOptions options = {});

} // namespace g2d
