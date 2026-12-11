#include "Core/TaskDispatcher.h"

#include <gtest/gtest.h>
#include <vector>

using namespace g2d;
using namespace std::chrono_literals;

namespace {
const TaskDispatcher::Clock::time_point kStart{};
}

TEST(TaskDispatcher, RunsTaskOnlyAfterDelay)
{
	TaskDispatcher dispatcher;
	int runCount = 0;
	const auto taskId = dispatcher.schedule(100ms, [&] { ++runCount; }, kStart);
	EXPECT_NE(taskId, TaskDispatcher::INVALID_TASK);
	EXPECT_EQ(dispatcher.runDue(kStart + 99ms), 0u);
	EXPECT_EQ(runCount, 0);
	EXPECT_TRUE(dispatcher.isPending(taskId));
	EXPECT_EQ(dispatcher.runDue(kStart + 100ms), 1u);
	EXPECT_EQ(runCount, 1);
	EXPECT_FALSE(dispatcher.isPending(taskId));
	EXPECT_EQ(dispatcher.runDue(kStart + 1s), 0u); // runs once
	EXPECT_EQ(runCount, 1);
}

TEST(TaskDispatcher, CancelledTaskNeverRuns)
{
	TaskDispatcher dispatcher;
	bool executed = false;
	const auto taskId = dispatcher.schedule(10ms, [&] { executed = true; }, kStart);
	EXPECT_TRUE(dispatcher.cancel(taskId));
	EXPECT_FALSE(dispatcher.cancel(taskId));
	EXPECT_EQ(dispatcher.pendingCount(), 0u);
	dispatcher.runDue(kStart + 1s);
	EXPECT_FALSE(executed);
}

TEST(TaskDispatcher, RunsInDueOrderThenRegistrationOrder)
{
	TaskDispatcher dispatcher;
	std::vector<int> order;
	dispatcher.schedule(30ms, [&] { order.push_back(3); }, kStart);
	dispatcher.schedule(10ms, [&] { order.push_back(1); }, kStart);
	dispatcher.schedule(10ms, [&] { order.push_back(2); }, kStart);
	dispatcher.runDue(kStart + 1s);
	EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
}

TEST(TaskDispatcher, TaskCanCancelLaterTaskOfSameBatch)
{
	TaskDispatcher dispatcher;
	bool secondRan = false;
	TaskDispatcher::TaskId secondTask = TaskDispatcher::INVALID_TASK;
	dispatcher.schedule(5ms, [&] { dispatcher.cancel(secondTask); }, kStart);
	secondTask = dispatcher.schedule(6ms, [&] { secondRan = true; }, kStart);
	EXPECT_EQ(dispatcher.runDue(kStart + 10ms), 1u);
	EXPECT_FALSE(secondRan);
}

TEST(TaskDispatcher, TaskScheduledWhileRunningWaitsForNextCall)
{
	TaskDispatcher dispatcher;
	int chainedRuns = 0;
	dispatcher.schedule(0ms, [&] { dispatcher.scheduleAt(kStart, [&] { ++chainedRuns; }); }, kStart);
	EXPECT_EQ(dispatcher.runDue(kStart), 1u);
	EXPECT_EQ(chainedRuns, 0);
	EXPECT_EQ(dispatcher.runDue(kStart), 1u);
	EXPECT_EQ(chainedRuns, 1);
}

TEST(TaskDispatcher, RecurringTaskRunsEveryInterval)
{
	TaskDispatcher dispatcher;
	std::vector<int> runs;
	const auto taskId = dispatcher.scheduleEvery(100ms, [&] { runs.push_back(1); }, kStart);
	EXPECT_NE(taskId, TaskDispatcher::INVALID_TASK);
	EXPECT_TRUE(dispatcher.isPending(taskId));

	EXPECT_EQ(dispatcher.runDue(kStart), 1u);
	EXPECT_EQ(dispatcher.runDue(kStart + 99ms), 0u);
	EXPECT_EQ(dispatcher.runDue(kStart + 100ms), 1u);
	EXPECT_EQ(dispatcher.runDue(kStart + 200ms), 1u);
	EXPECT_EQ(runs.size(), 3u);
	EXPECT_TRUE(dispatcher.isPending(taskId));
}

TEST(TaskDispatcher, RecurringTaskCanCancelItself)
{
	TaskDispatcher dispatcher;
	int runs = 0;
	TaskDispatcher::TaskId taskId = TaskDispatcher::INVALID_TASK;
	taskId = dispatcher.scheduleEvery(
	    10ms,
	    [&] {
		    ++runs;
		    dispatcher.cancel(taskId);
	    },
	    kStart);
	EXPECT_EQ(dispatcher.runDue(kStart), 1u);
	EXPECT_EQ(runs, 1);
	EXPECT_FALSE(dispatcher.isPending(taskId));
	EXPECT_EQ(dispatcher.runDue(kStart + 1s), 0u);
	EXPECT_EQ(runs, 1);
}

TEST(TaskDispatcher, RecurringTaskFallingBehindRunsOnceAndKeepsItsPhase)
{
	TaskDispatcher dispatcher;
	int runs = 0;
	const auto taskId = dispatcher.scheduleEvery(100ms, [&] { ++runs; }, kStart);
	EXPECT_EQ(dispatcher.runDue(kStart + 350ms), 1u); // one run, not three catch-up runs
	EXPECT_EQ(runs, 1);
	EXPECT_TRUE(dispatcher.isPending(taskId));
	EXPECT_EQ(dispatcher.runDue(kStart + 449ms), 0u);
	EXPECT_EQ(dispatcher.runDue(kStart + 450ms), 1u); // re-armed from the late run
	EXPECT_EQ(runs, 2);
}

TEST(TaskDispatcher, ScheduleEveryWithoutIntervalIsOneShot)
{
	TaskDispatcher dispatcher;
	int runs = 0;
	const auto taskId = dispatcher.scheduleEvery(0ms, [&] { ++runs; }, kStart);
	EXPECT_EQ(dispatcher.runDue(kStart), 1u);
	EXPECT_FALSE(dispatcher.isPending(taskId));
	EXPECT_EQ(dispatcher.runDue(kStart + 1s), 0u);
	EXPECT_EQ(runs, 1);
}
