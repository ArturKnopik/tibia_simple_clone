#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace g2d {

// One frame of a sprite: the top-left pixel of its rectangle in the sheet.
struct SpriteFrame
{
	int x = 0;
	int y = 0;
	bool operator==(const SpriteFrame&) const = default;
};

constexpr uint16_t NO_ANIMATION_GROUP = 0xFFFF;
constexpr int MIN_FRAME_MILLISECONDS = 16;
constexpr int DEFAULT_FRAME_MILLISECONDS = 200;
constexpr int MAX_SPRITE_TILES = 4; // largest sprite width/height, in tiles
constexpr int MAX_SPRITE_FRAMES = 64;

// Graphic definition shared by every asset type: which rectangles of which sheet make up the element.
// All frames have the same size; a sprite larger than a tile stands on its tile and extends up/left from it.
//
//   "sprite": {"sheet": "terrain", "size": [32, 32], "frameMs": 350, "isSynchronised": false,
//              "frames": [{"x": 0, "y": 32}, {"x": 32, "y": 32}]}
//
// A definition is data only. Instances in the world (tile items, missiles) keep their own animation phase,
// and the frame shown is picked by the animation timer of the definition's group (AnimationTimers).
struct SpriteDefinition
{
	std::string sheet;
	int width = 32; // pixels
	int height = 32;
	std::vector<SpriteFrame> frames{SpriteFrame{}};
	int frameMilliseconds = DEFAULT_FRAME_MILLISECONDS;
	// true: every instance shows the same frame (the shared timer of its group);
	// false: every instance starts at its own random frame.
	bool isSynchronised = true;
	// Index into Assets::animationGroups(), assigned while loading; NO_ANIMATION_GROUP for a still sprite
	// or a sprite whose frames are not driven by time (outfits, one-shot effects).
	uint16_t animationGroup = NO_ANIMATION_GROUP;

	int frameCount() const { return frames.empty() ? 1 : int(frames.size()); }
	bool isAnimated() const { return frames.size() > 1; }
	const SpriteFrame& frame(int index) const
	{
		static const SpriteFrame NONE;
		return frames.empty() ? NONE : frames[size_t(index) % frames.size()];
	}
	bool operator==(const SpriteDefinition&) const = default;
};

// Animations with the same number of frames and the same frame duration share one timer.
struct AnimationGroup
{
	int frameCount = 1;
	int frameMilliseconds = DEFAULT_FRAME_MILLISECONDS;
	bool operator==(const AnimationGroup&) const = default;
};

} // namespace g2d
