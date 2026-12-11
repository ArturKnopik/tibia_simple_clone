#include "Core/TaskDispatcher.h"

#include <algorithm>
#include <vector>

namespace g2d {

TaskDispatcher::TaskId TaskDispatcher::schedule(Clock::duration delay, Task task, Clock::time_point now)
{
	return scheduleAt(now + std::max(delay, Clock::duration::zero()), std::move(task));
}

TaskDispatcher::TaskId TaskDispatcher::scheduleAt(Clock::time_point dueTime, Task task)
{
	return addTask(dueTime, std::move(task), Clock::duration::zero());
}

TaskDispatcher::TaskId TaskDispatcher::scheduleEvery(Clock::duration interval, Task task, Clock::time_point firstDue)
{
	if (interval <= Clock::duration::zero()) {
		return scheduleAt(firstDue, std::move(task));
	}
	return addTask(firstDue, std::move(task), interval);
}

TaskDispatcher::TaskId TaskDispatcher::addTask(Clock::time_point dueTime, Task task, Clock::duration interval)
{
	TaskId taskId = m_nextTaskId++;
	if (taskId == INVALID_TASK) { // wrapped around
		taskId = m_nextTaskId++;
	}
	m_tasksByDueTime.emplace(QueueKey{dueTime, taskId}, Entry{std::move(task), interval});
	m_dueTimeById.emplace(taskId, dueTime);
	return taskId;
}

bool TaskDispatcher::cancel(TaskId taskId)
{
	const auto found = m_dueTimeById.find(taskId);
	if (found == m_dueTimeById.end()) {
		return false;
	}
	m_tasksByDueTime.erase(QueueKey{found->second, taskId});
	m_dueTimeById.erase(found);
	return true;
}

size_t TaskDispatcher::runDue(Clock::time_point now)
{
	// Snapshot first, so tasks scheduled by the running tasks are left for the next call.
	std::vector<QueueKey> dueKeys;
	for (auto entry = m_tasksByDueTime.begin(); entry != m_tasksByDueTime.end() && entry->first.first <= now; ++entry) {
		dueKeys.push_back(entry->first);
	}
	size_t executedCount = 0;
	for (const QueueKey& key : dueKeys) {
		auto node = m_tasksByDueTime.extract(key);
		if (node.empty()) {
			continue; // cancelled by an earlier task of this batch
		}
		Entry entry = std::move(node.mapped());
		Task task;
		if (entry.interval > Clock::duration::zero()) {
			// Re-arm before running so the task may cancel itself; running from a local copy keeps
			// the callback alive even when that cancellation erases the queued entry.
			task = entry.task;
			Clock::time_point nextDue = key.first + entry.interval;
			if (nextDue <= now) {
				nextDue = now + entry.interval; // fell behind: run once now, do not catch up in a burst
			}
			m_dueTimeById[key.second] = nextDue;
			m_tasksByDueTime.emplace(QueueKey{nextDue, key.second}, std::move(entry));
		} else {
			task = std::move(entry.task);
			m_dueTimeById.erase(key.second);
		}
		task();
		++executedCount;
	}
	return executedCount;
}

void TaskDispatcher::clear()
{
	m_tasksByDueTime.clear();
	m_dueTimeById.clear();
}

} // namespace g2d
