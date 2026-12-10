#include "Map/Pathfinding.h"

#include <algorithm>
#include <queue>
#include <unordered_map>

namespace g2d {

std::vector<Direction> findPath(const Position& from, const Position& target,
                                const std::function<bool(const Position&)>& isGoal,
                                const std::function<bool(const Position&)>& passable, PathOptions options)
{
	if (isGoal(from)) {
		return {};
	}
	struct Node
	{
		int estimatedCost, costSoFar;
		uint32_t order; // FIFO tie-break keeps results deterministic
		Position position;
		bool operator>(const Node& other) const
		{
			return estimatedCost != other.estimatedCost
			           ? estimatedCost > other.estimatedCost
			           : (costSoFar != other.costSoFar ? costSoFar < other.costSoFar : order > other.order);
		}
	};
	// goals are usually tiles next to the target, so stay below the true distance (admissible -> shortest paths)
	auto heuristic = [&](const Position& position) {
		return std::max(0, std::abs(int(position.x) - int(target.x)) + std::abs(int(position.y) - int(target.y)) - 2);
	};
	std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
	std::unordered_map<Position, std::pair<Position, int>, PositionHash> came; // pos -> (parent, g)
	uint32_t order = 0;
	open.push({heuristic(from), 0, order++, from});
	came[from] = {from, 0};
	int expanded = 0;
	while (!open.empty() && expanded < options.maxNodes) {
		const Node node = open.top();
		open.pop();
		if (came[node.position].second < node.costSoFar) {
			continue; // stale entry
		}
		if (isGoal(node.position) && node.position != from) {
			std::vector<Direction> path;
			for (Position step = node.position; step != from;) {
				const Position previous = came[step].first;
				path.push_back(directionTo(previous, step));
				step = previous;
			}
			std::reverse(path.begin(), path.end());
			return path;
		}
		++expanded;
		for (int directionIndex = 0; directionIndex < 4; ++directionIndex) {
			const Position neighbour = node.position.moved(static_cast<Direction>(directionIndex));
			if (neighbour == node.position) {
				continue;
			}
			if (std::max(std::abs(int(neighbour.x) - int(from.x)), std::abs(int(neighbour.y) - int(from.y))) >
			    options.maxDistance) {
				continue;
			}
			const int neighbourCost = node.costSoFar + 1;
			auto visited = came.find(neighbour);
			if (visited != came.end() && visited->second.second <= neighbourCost) {
				continue;
			}
			if (!passable(neighbour)) {
				continue;
			}
			came[neighbour] = {node.position, neighbourCost};
			open.push({neighbourCost + heuristic(neighbour), neighbourCost, order++, neighbour});
		}
	}
	return {};
}

} // namespace g2d
