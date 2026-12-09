#include "Core/Scheduler.h"

#include <gtest/gtest.h>
#include <vector>

using namespace g2d;
using namespace std::chrono_literals;

namespace {
const Scheduler::Clock::time_point kStart{};
}

TEST(Scheduler, RunsTaskOnlyAfterDelay)
{
	Scheduler scheduler;
	int runCount = 0;
	const auto taskId = scheduler.schedule(100ms, [&] { ++runCount; }, kStart);
	EXPECT_NE(taskId, Scheduler::INVALID_TASK);
	EXPECT_EQ(scheduler.runDue(kStart + 99ms), 0u);
	EXPECT_EQ(runCount, 0);
	EXPECT_TRUE(scheduler.isPending(taskId));
	EXPECT_EQ(scheduler.runDue(kStart + 100ms), 1u);
	EXPECT_EQ(runCount, 1);
	EXPECT_FALSE(scheduler.isPending(taskId));
	EXPECT_EQ(scheduler.runDue(kStart + 1s), 0u); // runs once
	EXPECT_EQ(runCount, 1);
}

TEST(Scheduler, CancelledTaskNeverRuns)
{
	Scheduler scheduler;
	bool executed = false;
	const auto taskId = scheduler.schedule(10ms, [&] { executed = true; }, kStart);
	EXPECT_TRUE(scheduler.cancel(taskId));
	EXPECT_FALSE(scheduler.cancel(taskId));
	EXPECT_EQ(scheduler.pendingCount(), 0u);
	scheduler.runDue(kStart + 1s);
	EXPECT_FALSE(executed);
}

TEST(Scheduler, RunsInDueOrderThenRegistrationOrder)
{
	Scheduler scheduler;
	std::vector<int> order;
	scheduler.schedule(30ms, [&] { order.push_back(3); }, kStart);
	scheduler.schedule(10ms, [&] { order.push_back(1); }, kStart);
	scheduler.schedule(10ms, [&] { order.push_back(2); }, kStart);
	scheduler.runDue(kStart + 1s);
	EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
}

TEST(Scheduler, TaskCanCancelLaterTaskOfSameBatch)
{
	Scheduler scheduler;
	bool secondRan = false;
	Scheduler::TaskId secondTask = Scheduler::INVALID_TASK;
	scheduler.schedule(5ms, [&] { scheduler.cancel(secondTask); }, kStart);
	secondTask = scheduler.schedule(6ms, [&] { secondRan = true; }, kStart);
	EXPECT_EQ(scheduler.runDue(kStart + 10ms), 1u);
	EXPECT_FALSE(secondRan);
}

TEST(Scheduler, TaskScheduledWhileRunningWaitsForNextCall)
{
	Scheduler scheduler;
	int chainedRuns = 0;
	scheduler.schedule(0ms, [&] { scheduler.scheduleAt(kStart, [&] { ++chainedRuns; }); }, kStart);
	EXPECT_EQ(scheduler.runDue(kStart), 1u);
	EXPECT_EQ(chainedRuns, 0);
	EXPECT_EQ(scheduler.runDue(kStart), 1u);
	EXPECT_EQ(chainedRuns, 1);
}
