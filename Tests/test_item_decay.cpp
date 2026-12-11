// Item decay bookkeeping: one dispatcher task per decaying instance, following the item as it moves.
#include "ItemDecay.h"

#include <gtest/gtest.h>

using namespace g2d;
using namespace std::chrono_literals;

namespace {

ItemTypes decayingTypes()
{
	ItemTypes types;
	ItemType fresh;
	fresh.id = 1;
	fresh.decayTime = 1000;
	fresh.decayTo = 2;
	types.add(fresh);
	ItemType rotten;
	rotten.id = 2;
	types.add(rotten);
	return types;
}

struct DecayFixture
{
	TaskDispatcher dispatcher;
	ItemTypes types = decayingTypes();
	std::vector<std::pair<uint32_t, DecayHolder>> expired;
	ItemDecay decay{dispatcher, types,
	                [this](uint32_t decayId, const DecayHolder& holder) { expired.emplace_back(decayId, holder); }};
	TaskDispatcher::Clock::time_point start = TaskDispatcher::Clock::now();
};

} // namespace

TEST(ItemDecay, OnlyDecayingTypesGetADecay)
{
	DecayFixture fixture;
	Item still(2);
	fixture.decay.track(still, DecayHolder::onTile({1, 1, 7}), fixture.start);
	EXPECT_EQ(still.decayId, 0u);
	EXPECT_EQ(fixture.decay.activeCount(), 0u);
	EXPECT_EQ(fixture.dispatcher.pendingCount(), 0u);
}

TEST(ItemDecay, RunsOnTheDispatcherAndFollowsTheItem)
{
	DecayFixture fixture;
	Item item(1);
	fixture.decay.prepare(item);
	ASSERT_NE(item.decayId, 0u);
	fixture.decay.track(item, DecayHolder::onTile({1, 1, 7}), fixture.start);
	EXPECT_EQ(fixture.dispatcher.pendingCount(), 1u);

	// moving it (a copy carries the same id) only changes the holder; the deadline stays
	Item moved = item;
	fixture.decay.track(moved, DecayHolder::carriedBy(42), fixture.start + 600ms);
	EXPECT_EQ(fixture.dispatcher.pendingCount(), 1u);
	EXPECT_EQ(fixture.decay.remainingMilliseconds(moved, fixture.start + 600ms), 400u);

	fixture.dispatcher.runDue(fixture.start + 999ms);
	EXPECT_TRUE(fixture.expired.empty());
	fixture.dispatcher.runDue(fixture.start + 1000ms);
	ASSERT_EQ(fixture.expired.size(), 1u);
	EXPECT_EQ(fixture.expired[0].first, item.decayId);
	EXPECT_EQ(fixture.expired[0].second.kind, DecayHolder::Kind::Player);
	EXPECT_EQ(fixture.expired[0].second.playerId, 42u);
	EXPECT_EQ(fixture.decay.activeCount(), 0u);
}

TEST(ItemDecay, PauseKeepsTheTimeLeftAndTrackResumesIt)
{
	DecayFixture fixture;
	Item item(1);
	fixture.decay.track(item, DecayHolder::carriedBy(7), fixture.start);
	fixture.decay.pause(item, fixture.start + 300ms); // logout
	EXPECT_EQ(item.decayId, 0u);
	EXPECT_EQ(item.decayRemaining, 700u);
	EXPECT_EQ(fixture.decay.remainingMilliseconds(item, fixture.start + 5s), 700u);
	EXPECT_EQ(fixture.dispatcher.pendingCount(), 0u);

	const auto login = fixture.start + 10s;
	fixture.decay.track(item, DecayHolder::carriedBy(8), login);
	EXPECT_EQ(item.decayRemaining, 0u);
	fixture.dispatcher.runDue(login + 699ms);
	EXPECT_TRUE(fixture.expired.empty());
	fixture.dispatcher.runDue(login + 700ms);
	EXPECT_EQ(fixture.expired.size(), 1u);
}

TEST(ItemDecay, StopAndClearCancelTheTasks)
{
	DecayFixture fixture;
	Item first(1), second(1);
	fixture.decay.track(first, DecayHolder::onTile({1, 1, 7}), fixture.start);
	fixture.decay.track(second, DecayHolder::onTile({2, 1, 7}), fixture.start);
	EXPECT_NE(first.decayId, second.decayId);
	fixture.decay.stop(first);
	EXPECT_EQ(fixture.decay.activeCount(), 1u);
	fixture.decay.clear();
	EXPECT_EQ(fixture.dispatcher.pendingCount(), 0u);
	fixture.dispatcher.runDue(fixture.start + 2s);
	EXPECT_TRUE(fixture.expired.empty());
}
