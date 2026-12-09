#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <unordered_map>
#include <utility>

namespace g2d {

// Delayed task queue driven by the owner's loop (the server calls runDue() every tick).
// Tasks run in (due time, registration order) order; any task can be cancelled before it runs.
// Not thread-safe: use it from a single thread (the game executor).
class Scheduler
{
public:
	using Clock = std::chrono::steady_clock;
	using TaskId = uint32_t;
	using Task = std::function<void()>;
	static constexpr TaskId INVALID_TASK = 0;

	// Registers a task executed once `delay` has passed since `now`. Returns its id (never INVALID_TASK).
	TaskId schedule(Clock::duration delay, Task task, Clock::time_point now = Clock::now());
	TaskId scheduleAt(Clock::time_point dueTime, Task task);
	// Removes a pending task; returns false when it already ran, was cancelled or never existed.
	bool cancel(TaskId taskId);
	bool isPending(TaskId taskId) const { return m_dueTimeById.contains(taskId); }
	size_t pendingCount() const { return m_dueTimeById.size(); }
	// Runs every task due at `now`. Tasks registered while running wait for the next call,
	// tasks cancelled by an earlier task of the same batch do not run. Returns the number executed.
	size_t runDue(Clock::time_point now);
	void clear();

private:
	using QueueKey = std::pair<Clock::time_point, TaskId>;

	std::map<QueueKey, Task> m_tasksByDueTime;
	std::unordered_map<TaskId, Clock::time_point> m_dueTimeById;
	TaskId m_nextTaskId = 1;
};

} // namespace g2d
