#pragma once
#include <compare>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>

namespace g2d {

constexpr int MAX_Z = 15;              // floors 0..15: lower z = higher floor
constexpr int SURFACE_Z = 7;           // ground level
constexpr int MAX_COORDINATE = 0xFFFF; // x and y span the whole uint16 range: the world has no other bounds

enum class Direction : uint8_t
{
	North = 0,
	East = 1,
	South = 2,
	West = 3
};

inline bool isValidDirection(uint8_t direction) { return direction <= 3; }

struct Position
{
	uint16_t x = 0;
	uint16_t y = 0;
	uint8_t z = 0;

	auto operator<=>(const Position&) const = default;

	// Returns the neighbouring position; returns *this unchanged when it would leave the coordinate space.
	Position moved(Direction direction) const
	{
		int movedX = x, movedY = y;
		switch (direction) {
			case Direction::North:
				--movedY;
				break;
			case Direction::South:
				++movedY;
				break;
			case Direction::East:
				++movedX;
				break;
			case Direction::West:
				--movedX;
				break;
		}
		if (movedX < 0 || movedY < 0 || movedX > MAX_COORDINATE || movedY > MAX_COORDINATE) {
			return *this;
		}
		return {static_cast<uint16_t>(movedX), static_cast<uint16_t>(movedY), z};
	}
	uint64_t key() const { return (uint64_t(z) << 32) | (uint64_t(y) << 16) | uint64_t(x); }
	std::string str() const
	{
		return "(" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z) + ")";
	}
	bool isAdjacent(const Position& other) const
	{
		return z == other.z && std::abs(int(x) - int(other.x)) <= 1 && std::abs(int(y) - int(other.y)) <= 1;
	}
};

struct PositionHash
{
	size_t operator()(const Position& position) const noexcept { return std::hash<uint64_t>{}(position.key()); }
};

inline Direction directionTo(const Position& from, const Position& to)
{
	int deltaX = int(to.x) - int(from.x), deltaY = int(to.y) - int(from.y);
	if (std::abs(deltaX) > std::abs(deltaY)) {
		return deltaX > 0 ? Direction::East : Direction::West;
	}
	return deltaY > 0 ? Direction::South : Direction::North;
}

} // namespace g2d
