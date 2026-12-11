#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <utility>

namespace g2d {

// Central task queue driven by the owner's loop (the server calls runDue() every tick).
// One-shot and recurring tasks run in (due time, registration order) order; any task can be cancelled.
// Recurring tasks are re-armed at due + interval, so their cadence does not drift with the tick.
// Not thread-safe: use it from a single thread (the game executor).
class TaskDispatcher
{
public:
	using Clock = std::chrono::steady_clock;
	using TaskId = uint32_t;
	using Task = std::function<void()>;
	static constexpr TaskId INVALID_TASK = 0;

	// Registers a task executed once `delay` has passed since `now`. Returns its id (never INVALID_TASK).
	TaskId schedule(Clock::duration delay, Task task, Clock::time_point now = Clock::now());
	TaskId scheduleAt(Clock::time_point dueTime, Task task);
	// Registers a recurring task: first run at `firstDue`, then every `interval` from the previous due time.
	// A zero or negative interval registers a one-shot task.
	TaskId scheduleEvery(Clock::duration interval, Task task, Clock::time_point firstDue = Clock::now());
	// Removes a pending task (also the next run of a recurring one); returns false when it already ran or never
	// existed.
	bool cancel(TaskId taskId);
	bool isPending(TaskId taskId) const { return m_dueTimeById.contains(taskId); }
	size_t pendingCount() const { return m_dueTimeById.size(); }
	// Runs every task due at `now`. Tasks registered while running wait for the next call,
	// tasks cancelled by an earlier task of the same batch do not run. Recurring tasks that fell
	// behind run once and are re-armed from `now`, so a lag spike does not cause a burst of catch-up runs.
	// Returns the number executed.
	size_t runDue(Clock::time_point now);
	void clear();

private:
	struct Entry
	{
		Task task;
		Clock::duration interval{0};
	};
	using QueueKey = std::pair<Clock::time_point, TaskId>;

	TaskId addTask(Clock::time_point dueTime, Task task, Clock::duration interval);
	std::map<QueueKey, Entry> m_tasksByDueTime;
	std::unordered_map<TaskId, Clock::time_point> m_dueTimeById;
	TaskId m_nextTaskId = 1;
};

} // namespace g2d
