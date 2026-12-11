#include "Sprite/AnimationTimers.h"

#include <algorithm>
#include <random>

namespace g2d {

void AnimationTimers::reset(const std::vector<AnimationGroup>& groups)
{
	m_timers.clear();
	m_timers.reserve(groups.size());
	for (const AnimationGroup& group : groups) {
		m_timers.push_back(Timer{group});
	}
}

void AnimationTimers::update(int64_t nowMilliseconds)
{
	for (Timer& timer : m_timers) {
		if (nowMilliseconds < timer.nextChangeMilliseconds) {
			continue;
		}
		const int64_t duration = std::max(MIN_FRAME_MILLISECONDS, timer.group.frameMilliseconds);
		const int64_t step = nowMilliseconds >= 0 ? nowMilliseconds / duration : 0;
		timer.currentFrame = int(step % std::max(1, timer.group.frameCount));
		timer.nextChangeMilliseconds = (step + 1) * duration;
	}
}

int AnimationTimers::groupFrame(uint16_t group) const
{
	return group < m_timers.size() ? m_timers[group].currentFrame : 0;
}

int AnimationTimers::frame(const SpriteDefinition& sprite, uint8_t phase) const
{
	if (!sprite.isAnimated() || sprite.animationGroup >= m_timers.size()) {
		return 0;
	}
	const Timer& timer = m_timers[sprite.animationGroup];
	if (timer.group.frameCount != sprite.frameCount()) {
		return 0; // edited since the groups were built (map editor): still frame until they are rebuilt
	}
	const int offset = sprite.isSynchronised ? 0 : int(phase);
	return (timer.currentFrame + offset) % sprite.frameCount();
}

uint8_t randomAnimationPhase()
{
	thread_local std::minstd_rand generator{std::random_device{}()};
	return uint8_t(std::uniform_int_distribution<int>(0, 255)(generator));
}

} // namespace g2d
