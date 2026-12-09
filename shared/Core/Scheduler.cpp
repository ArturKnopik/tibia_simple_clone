#include "Core/Scheduler.h"

#include <vector>

namespace g2d {

Scheduler::TaskId Scheduler::schedule(Clock::duration delay, Task task, Clock::time_point now)
{
	return scheduleAt(now + std::max(delay, Clock::duration::zero()), std::move(task));
}

Scheduler::TaskId Scheduler::scheduleAt(Clock::time_point dueTime, Task task)
{
	TaskId taskId = m_nextTaskId++;
	if (taskId == INVALID_TASK) { // wrapped around
		taskId = m_nextTaskId++;
	}
	m_tasksByDueTime.emplace(QueueKey{dueTime, taskId}, std::move(task));
	m_dueTimeById.emplace(taskId, dueTime);
	return taskId;
}

bool Scheduler::cancel(TaskId taskId)
{
	const auto found = m_dueTimeById.find(taskId);
	if (found == m_dueTimeById.end()) {
		return false;
	}
	m_tasksByDueTime.erase(QueueKey{found->second, taskId});
	m_dueTimeById.erase(found);
	return true;
}

size_t Scheduler::runDue(Clock::time_point now)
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
		m_dueTimeById.erase(key.second);
		node.mapped()();
		++executedCount;
	}
	return executedCount;
}

void Scheduler::clear()
{
	m_tasksByDueTime.clear();
	m_dueTimeById.clear();
}

} // namespace g2d
