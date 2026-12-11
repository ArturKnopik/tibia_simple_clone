#include "ItemDecay.h"

#include <algorithm>

namespace g2d {

void ItemDecay::prepare(Item& item)
{
	if (item.decayId != 0) {
		return;
	}
	const ItemType* type = m_types.get(item.typeId);
	if (!type || !type->decays()) {
		return;
	}
	item.decayId = m_nextDecayId++;
	if (m_nextDecayId == 0) {
		m_nextDecayId = 1; // 0 means "not decaying"
	}
}

void ItemDecay::track(Item& item, const DecayHolder& holder, Clock::time_point now)
{
	prepare(item);
	if (item.decayId == 0) {
		return;
	}
	if (auto found = m_entries.find(item.decayId); found != m_entries.end()) {
		found->second.holder = holder; // moved: the pending task stays as it is
		return;
	}
	const ItemType* type = m_types.get(item.typeId);
	const uint32_t milliseconds = item.decayRemaining > 0 ? item.decayRemaining : type->decayTime;
	item.decayRemaining = 0;
	const uint32_t decayId = item.decayId;
	Entry entry;
	entry.due = now + std::chrono::milliseconds(milliseconds);
	entry.holder = holder;
	entry.task = m_dispatcher.scheduleAt(entry.due, [this, decayId] { expire(decayId); });
	m_entries.emplace(decayId, entry);
}

void ItemDecay::pause(Item& item, Clock::time_point now)
{
	const auto found = item.decayId ? m_entries.find(item.decayId) : m_entries.end();
	if (found == m_entries.end()) {
		item.decayId = 0;
		return;
	}
	const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(found->second.due - now).count();
	item.decayRemaining = uint32_t(std::max<int64_t>(1, left)); // 1: due now, decays right after the resume
	m_dispatcher.cancel(found->second.task);
	m_entries.erase(found);
	item.decayId = 0;
}

void ItemDecay::stop(Item& item)
{
	if (const auto found = item.decayId ? m_entries.find(item.decayId) : m_entries.end(); found != m_entries.end()) {
		m_dispatcher.cancel(found->second.task);
		m_entries.erase(found);
	}
	item.decayId = 0;
	item.decayRemaining = 0;
}

uint32_t ItemDecay::remainingMilliseconds(const Item& item, Clock::time_point now) const
{
	if (const auto found = item.decayId ? m_entries.find(item.decayId) : m_entries.end(); found != m_entries.end()) {
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(found->second.due - now).count();
		return uint32_t(std::max<int64_t>(1, left));
	}
	return item.decayRemaining;
}

std::optional<DecayHolder> ItemDecay::holderOf(uint32_t decayId) const
{
	const auto found = m_entries.find(decayId);
	return found == m_entries.end() ? std::nullopt : std::optional<DecayHolder>(found->second.holder);
}

void ItemDecay::clear()
{
	for (const auto& [decayId, entry] : m_entries) {
		m_dispatcher.cancel(entry.task);
	}
	m_entries.clear();
}

void ItemDecay::expire(uint32_t decayId)
{
	const auto found = m_entries.find(decayId);
	if (found == m_entries.end()) {
		return;
	}
	const DecayHolder holder = found->second.holder;
	m_entries.erase(found); // before the handler: the transformed item may start a new decay
	m_onExpired(decayId, holder);
}

} // namespace g2d
