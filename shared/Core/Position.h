#pragma once
#include <compare>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>

namespace g2d {

constexpr int MAX_Z = 15;     // floors 0..15, TFS convention: lower z = higher floor
constexpr int SURFACE_Z = 7;  // ground level

enum class Direction : uint8_t { North = 0, East = 1, South = 2, West = 3 };

inline bool isValidDirection(uint8_t d) {
    return d <= 3;
}

struct Position {
    uint16_t x = 0;
    uint16_t y = 0;
    uint8_t z = 0;

    auto operator<=>(const Position&) const = default;

    // Returns the neighbouring position; returns *this unchanged when it would leave the coordinate space.
    Position moved(Direction d) const {
        int nx = x, ny = y;
        switch (d) {
            case Direction::North:
                --ny;
                break;
            case Direction::South:
                ++ny;
                break;
            case Direction::East:
                ++nx;
                break;
            case Direction::West:
                --nx;
                break;
        }
        if (nx < 0 || ny < 0 || nx > 0xFFFF || ny > 0xFFFF) {
            return *this;
        }
        return {static_cast<uint16_t>(nx), static_cast<uint16_t>(ny), z};
    }
    uint64_t key() const { return (uint64_t(z) << 32) | (uint64_t(y) << 16) | uint64_t(x); }
    std::string str() const { return "(" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + ")"; }
    bool isAdjacent(const Position& o) const { return z == o.z && std::abs(int(x) - int(o.x)) <= 1 && std::abs(int(y) - int(o.y)) <= 1; }
};

struct PositionHash {
    size_t operator()(const Position& p) const noexcept { return std::hash<uint64_t>{}(p.key()); }
};

inline Direction directionTo(const Position& from, const Position& to) {
    int dx = int(to.x) - int(from.x), dy = int(to.y) - int(from.y);
    if (std::abs(dx) > std::abs(dy)) {
        return dx > 0 ? Direction::East : Direction::West;
    }
    return dy > 0 ? Direction::South : Direction::North;
}

}  // namespace g2d
