#pragma once
#include "Core/Position.h"
#include "Core/TaskDispatcher.h"
#include "Item/Item.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>

namespace g2d {

// Where a decaying item instance is: on a tile, or carried by a player (inventory or equipment).
struct DecayHolder
{
	enum class Kind : uint8_t
	{
		Tile,
		Player,
	};
	Kind kind = Kind::Tile;
	Position position;     // Kind::Tile
	uint32_t playerId = 0; // Kind::Player

	static DecayHolder onTile(const Position& position) { return {Kind::Tile, position, 0}; }
	static DecayHolder carriedBy(uint32_t playerId) { return {Kind::Player, {}, playerId}; }
};

// Bookkeeping of decaying item instances (ItemType::decayTime / decayTo). Items are values that get copied as they
// move, so a decaying instance carries an id (Item::decayId); this registry maps the id to its pending task in the
// game's TaskDispatcher and to the holder the item was last placed in. There is no timer of its own: every decay
// is one one-shot dispatcher task. When it runs, the game looks the item up at its holder and transforms it.
//
// Usage: prepare() an item before placing it, track() it once it is placed (starts the decay of a new instance,
// or records the new holder of a moving one). pause() keeps the remaining time in the item (Item::decayRemaining)
// while it is out of the world (a logged-out player), track() resumes it.
class ItemDecay
{
public:
	using Clock = TaskDispatcher::Clock;
	using ExpiredHandler = std::function<void(uint32_t decayId, const DecayHolder& holder)>;

	ItemDecay(TaskDispatcher& dispatcher, const ItemTypes& types, ExpiredHandler onExpired)
	    : m_dispatcher(dispatcher), m_types(types), m_onExpired(std::move(onExpired))
	{}
	ItemDecay(const ItemDecay&) = delete;
	ItemDecay& operator=(const ItemDecay&) = delete;

	// Gives a not yet decaying instance of a decaying type its decay id. Nothing for other items.
	void prepare(Item& item);
	// The item now lies at `holder`: schedules its decay the first time, else only records the holder.
	void track(Item& item, const DecayHolder& holder, Clock::time_point now);
	// Stops the decay and keeps the time left in item.decayRemaining.
	void pause(Item& item, Clock::time_point now);
	// Forgets the decay of an instance that left the game for good.
	void stop(Item& item);
	// Time left before the item decays (a paused one: its saved time; 0 = does not decay).
	uint32_t remainingMilliseconds(const Item& item, Clock::time_point now) const;
	std::optional<DecayHolder> holderOf(uint32_t decayId) const;

	size_t activeCount() const { return m_entries.size(); }
	void clear(); // drops every pending decay (the dispatcher's tasks included)

private:
	struct Entry
	{
		TaskDispatcher::TaskId task = TaskDispatcher::INVALID_TASK;
		Clock::time_point due;
		DecayHolder holder;
	};
	void expire(uint32_t decayId);

	TaskDispatcher& m_dispatcher;
	const ItemTypes& m_types;
	ExpiredHandler m_onExpired;
	std::unordered_map<uint32_t, Entry> m_entries;
	uint32_t m_nextDecayId = 1;
};

} // namespace g2d
