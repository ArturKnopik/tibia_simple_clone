#pragma once
#include "Sprite/SpriteDefinition.h"

#include <cstdint>
#include <vector>

namespace g2d {

// One timer per animation group (Assets::animationGroups()), never one per object. The timers are created when
// the assets are loaded (reset) and advanced once per rendered frame (update), which costs one comparison per
// group; drawing an animated object then only reads the current frame of its group.
//
// Timers follow the clock (frame = time / frameMs % frameCount), so a group's frame does not depend on when
// update() was called first and every client shows synchronised animations alike.
class AnimationTimers
{
public:
	void reset(const std::vector<AnimationGroup>& groups);
	void update(int64_t nowMilliseconds);

	// Frame of the sprite to show. `phase` is the instance's own start offset; it only matters when the sprite is
	// not synchronised. Still sprites and sprites without a (valid) group show their first frame.
	int frame(const SpriteDefinition& sprite, uint8_t phase = 0) const;
	// Current frame of a group's timer (0 for an unknown group).
	int groupFrame(uint16_t group) const;
	size_t timerCount() const { return m_timers.size(); }

private:
	struct Timer
	{
		AnimationGroup group;
		int currentFrame = 0;
		int64_t nextChangeMilliseconds = INT64_MIN; // the frame stays valid until then
	};
	std::vector<Timer> m_timers;
};

// Random start phase for a non-synchronised instance: picks a random frame of any animation.
uint8_t randomAnimationPhase();

} // namespace g2d
