#pragma once
#include "Protocol/Protocol.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace g2d {

// A spell registered by a Lua script (Lua/lib/core.lua Spell + Engine.registerSpell).
// `area` offsets are relative to the caster when range == 0, or to the current attack target when range > 0.
// Damage is applied once to every monster standing on an affected tile.
struct Spell
{
	std::string words; // incantation, matched case-insensitively
	int level = 1;
	int mana = 0;
	std::chrono::milliseconds cooldown{0};
	int range = 0; // 0 = centred on the caster, > 0 = needs an attack target within range
	std::vector<std::pair<int, int>> area{{0, 0}};
	int minDamage = 0;
	int maxDamage = 0;
	std::optional<EffectId> effect;   // played on every affected tile
	std::optional<MissileId> missile; // flies from the caster to the centre
	std::string message;              // optional status message on a successful cast
};

} // namespace g2d
