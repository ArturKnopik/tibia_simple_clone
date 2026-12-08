#include "Map/Pathfinding.h"

#include <algorithm>
#include <queue>
#include <unordered_map>

namespace g2d {

std::vector<Direction> findPath(const Position& from, const Position& target, const std::function<bool(const Position&)>& isGoal,
                                const std::function<bool(const Position&)>& passable, PathOptions opts) {
    if (isGoal(from)) {
        return {};
    }
    struct Node {
        int f, g;
        uint32_t order;  // FIFO tie-break keeps results deterministic
        Position p;
        bool operator>(const Node& o) const { return f != o.f ? f > o.f : (g != o.g ? g < o.g : order > o.order); }
    };
    // goals are usually tiles next to the target, so stay below the true distance (admissible -> shortest paths)
    auto h = [&](const Position& p) { return std::max(0, std::abs(int(p.x) - int(target.x)) + std::abs(int(p.y) - int(target.y)) - 2); };
    std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
    std::unordered_map<Position, std::pair<Position, int>, PositionHash> came;  // pos -> (parent, g)
    uint32_t order = 0;
    open.push({h(from), 0, order++, from});
    came[from] = {from, 0};
    int expanded = 0;
    while (!open.empty() && expanded < opts.maxNodes) {
        const Node n = open.top();
        open.pop();
        if (came[n.p].second < n.g) {
            continue;  // stale entry
        }
        if (isGoal(n.p) && n.p != from) {
            std::vector<Direction> path;
            for (Position p = n.p; p != from;) {
                const Position prev = came[p].first;
                path.push_back(directionTo(prev, p));
                p = prev;
            }
            std::reverse(path.begin(), path.end());
            return path;
        }
        ++expanded;
        for (int d = 0; d < 4; ++d) {
            const Position nb = n.p.moved(static_cast<Direction>(d));
            if (nb == n.p) {
                continue;
            }
            if (std::max(std::abs(int(nb.x) - int(from.x)), std::abs(int(nb.y) - int(from.y))) > opts.maxDistance) {
                continue;
            }
            const int g = n.g + 1;
            auto it = came.find(nb);
            if (it != came.end() && it->second.second <= g) {
                continue;
            }
            if (!passable(nb)) {
                continue;
            }
            came[nb] = {n.p, g};
            open.push({g + h(nb), g, order++, nb});
        }
    }
    return {};
}

}  // namespace g2d
