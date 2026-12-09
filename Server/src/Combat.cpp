// Combat, monsters, spawns and experience (part of Game).
#include "Core/Log.h"
#include "Game.h"
#include "Map/Pathfinding.h"
#include "Map/Viewport.h"
#include "ScriptEngine.h"

#include <algorithm>
#include <cctype>

namespace g2d {

using namespace std::chrono_literals;

constexpr auto PLAYER_ATTACK_INTERVAL = 1500ms;
constexpr auto MONSTER_THINK_INTERVAL = 200ms;
constexpr auto PLAYER_REGEN_INTERVAL = 2000ms;
constexpr auto CORPSE_DECAY = 30s;
constexpr int HIT_CHANCE = 85;          // percent of attacks that are not missed
constexpr int MAX_BLOCK_CHANCE = 75;    // defense never blocks more than this, in percent
constexpr int CHASE_PATH_DISTANCE = 20; // how far the path search of a chasing monster may look

static std::string lower(std::string s)
{
	for (char& c : s) {
		c = char(std::tolower(static_cast<unsigned char>(c)));
	}
	return s;
}

static int chebyshev(const Position& a, const Position& b)
{
	return std::max(std::abs(int(a.x) - int(b.x)), std::abs(int(a.y) - int(b.y)));
}

int Game::random(int lo, int hi)
{
	if (hi <= lo) {
		return lo;
	}
	return std::uniform_int_distribution<int>(lo, hi)(m_random);
}

uint64_t Game::experienceForLevel(int level)
{
	// level 1: 0, 2: 100, 3: 300, 4: 600, 5: 1000 ...
	const uint64_t l = uint64_t(std::max(1, level));
	return 50 * (l - 1) * l;
}

bool Game::isProtectionZone(const Position& pos) const
{
	const Tile* t = g_map.getTile(pos);
	return t && (t->flags & TILE_PROTECTION_ZONE);
}

// ---------------------------------------------------------------- monster types and spawns (registered by Lua)

bool Game::registerMonsterType(MonsterType type, std::string& error)
{
	if (type.name.empty()) {
		error = "monster type without a name";
		return false;
	}
	if (type.corpse && !m_items.get(type.corpse)) {
		error = "monster " + type.name + ": unknown corpse item " + std::to_string(type.corpse);
		return false;
	}
	const std::string key = lower(type.name);
	if (m_monsterTypes.contains(key)) {
		error = "duplicate monster type " + type.name;
		return false;
	}
	m_monsterTypes.emplace(key, std::make_shared<const MonsterType>(std::move(type)));
	return true;
}

const MonsterType* Game::monsterType(const std::string& name) const
{
	auto it = m_monsterTypes.find(lower(name));
	return it == m_monsterTypes.end() ? nullptr : it->second.get();
}

// A free tile in the spawn area (away from players after the initial fill), or nothing.
std::optional<Position> Game::spawnPosition(const Spawn& spawn, bool initial)
{
	for (int attempt = 0; attempt < 20; ++attempt) {
		const int x = int(spawn.center.x) + random(-spawn.radius, spawn.radius);
		const int y = int(spawn.center.y) + random(-spawn.radius, spawn.radius);
		if (x < 0 || y < 0 || x > 0xFFFF || y > 0xFFFF) {
			continue;
		}
		const Position p{uint16_t(x), uint16_t(y), spawn.center.z};
		const Tile* tile = g_map.getTile(p);
		if (!Map::isValidPosition(p) || !tile || !tile->isFree(m_items) || tile->transitionItem() ||
		    isProtectionZone(p)) {
			continue;
		}
		bool playerClose = false;
		for (Player* pl : spectators(p)) {
			if (pl->pos.z == p.z && chebyshev(pl->pos, p) <= 3) {
				playerClose = true;
			}
		}
		if (!playerClose || initial) {
			return p;
		}
	}
	return std::nullopt;
}

// The first pass fills every spawn; afterwards one missing monster per spawn and respawn interval comes back.
void Game::updateSpawns(Clock::time_point t)
{
	if (!m_config.spawnMonsters) {
		return;
	}
	for (size_t i = 0; i < m_spawns.size(); ++i) {
		Spawn& sp = m_spawns[i];
		bool missing = false;
		for (Spawn::Entry& entry : sp.monsters) {
			std::erase_if(entry.alive, [&](uint32_t id) { return getCreature(id) == nullptr; });
			missing = missing || int(entry.alive.size()) < entry.count;
		}
		if (!missing || t < sp.nextSpawnAt) {
			continue;
		}
		const bool initial = sp.nextSpawnAt == Clock::time_point{};
		int budget = initial ? INT32_MAX : 1;
		for (Spawn::Entry& entry : sp.monsters) {
			while (budget > 0 && int(entry.alive.size()) < entry.count) {
				const auto pos = spawnPosition(sp, initial);
				Monster* m = pos ? createMonster(entry.monster, *pos) : nullptr;
				if (!m) {
					break;
				}
				m->spawnIndex = int(i);
				m->home = sp.center;
				m->wanderRadius = std::max(1, sp.radius);
				entry.alive.push_back(m->id());
				--budget;
			}
		}
		sp.nextSpawnAt = t + std::chrono::seconds(sp.respawnSec);
	}
}

Monster* Game::createMonster(const std::string& typeName, const Position& pos)
{
	const auto found = m_monsterTypes.find(lower(typeName));
	if (found == m_monsterTypes.end()) {
		return nullptr;
	}
	auto free = findFreePosition(pos, 2);
	if (!free) {
		return nullptr;
	}
	const std::shared_ptr<const MonsterType>& type = found->second;
	auto mon = std::make_unique<Monster>();
	mon->type = type;
	mon->info.id = m_nextMonsterId++;
	mon->info.name = type->name;
	mon->info.type = CreatureType::Monster;
	mon->info.outfit = type->outfit;
	mon->info.stepMs = uint16_t(type->stepMs);
	mon->info.dir = static_cast<Direction>(random(0, 3));
	mon->health = mon->maxHealth = type->health;
	mon->info.health = 100;
	mon->home = *free;
	mon->events = type->events;
	mon->nextWanderAt = now() + std::chrono::milliseconds(random(500, 3000));
	Monster* raw = mon.get();
	m_creatures[raw->id()] = std::move(mon);
	placeCreature(*raw, *free);
	for (Player* s : spectators(raw->pos)) {
		sendCreatureAdd(*s, *raw);
	}
	return raw;
}

// ---------------------------------------------------------------- messages

void Game::sendPlayerStats(Player& p)
{
	auto w = message(ServerOp::PlayerStats);
	w.add<uint32_t>(uint32_t(std::max(0, p.health)));
	w.add<uint32_t>(uint32_t(p.maxHealth));
	w.add<uint16_t>(uint16_t(p.level));
	w.add<uint64_t>(p.experience);
	w.add<uint64_t>(experienceForLevel(p.level));
	w.add<uint64_t>(experienceForLevel(p.level + 1));
	const auto clamp16 = [](int v) { return uint16_t(int16_t(std::clamp(v, -32768, 32767))); };
	w.add<uint16_t>(clamp16(p.bonus.attack));
	w.add<uint16_t>(clamp16(p.bonus.defense));
	w.add<uint16_t>(clamp16(p.level / 3 + p.bonus.armor));
	w.add<uint16_t>(clamp16(p.bonus.speed));
	p.send(std::move(w));
}

void Game::sendCreatureHealth(Creature& c)
{
	for (Player* s : spectators(c.pos)) {
		auto w = message(ServerOp::CreatureHealth);
		w.add<uint32_t>(c.id());
		w.addByte(c.info.health);
		s->send(std::move(w));
	}
}

void Game::sendAnimatedText(const Position& pos, TextColor color, const std::string& text)
{
	for (Player* s : spectators(pos)) {
		auto w = message(ServerOp::AnimatedText);
		w.addPosition(pos);
		w.addByte(uint8_t(color));
		w.addString(text.substr(0, 16));
		s->send(std::move(w));
	}
}

void Game::setAttackTarget(Creature& c, uint32_t targetId)
{
	if (c.attackTarget == targetId) {
		return;
	}
	c.attackTarget = targetId;
	if (c.isPlayer()) {
		auto w = message(ServerOp::AttackTarget);
		w.add<uint32_t>(targetId);
		static_cast<Player&>(c).send(std::move(w));
	}
}

void Game::clearTargetsOn(uint32_t id)
{
	for (auto& [cid, c] : m_creatures) {
		if (c->attackTarget == id) {
			setAttackTarget(*c, 0);
		}
	}
}

// ---------------------------------------------------------------- health / experience

void Game::changeHealth(Creature& c, Creature* source, int delta)
{
	if (c.isNpc() || c.isDead() || delta == 0) {
		return;
	}
	const uint32_t id = c.id();
	const uint32_t sourceId = source ? source->id() : 0;
	delta = m_scripts->onHealthChange(c, source, delta); // healthchange creature events may change the amount
	Creature* target = getCreature(id);
	source = sourceId ? getCreature(sourceId) : nullptr;
	if (!target || target->isDead() || delta == 0) {
		return;
	}
	const int before = target->health;
	target->health = std::clamp(target->health + delta, 0, target->maxHealth);
	const int real = target->health - before;
	if (real == 0) {
		return;
	}
	if (real < 0) {
		sendAnimatedText(target->pos, target->isPlayer() ? TextColor::PlayerDamage : TextColor::Damage,
		                 std::to_string(-real));
	} else if (!source || source != target) {
		sendAnimatedText(target->pos, TextColor::Heal, "+" + std::to_string(real));
	}
	const uint8_t pct = target->healthPercent();
	if (pct != target->info.health) {
		target->info.health = pct;
		sendCreatureHealth(*target);
	}
	if (target->isPlayer()) {
		auto& p = static_cast<Player&>(*target);
		if (real < 0) {
			p.lastCombatAt = now();
		}
		sendPlayerStats(p);
	}
	if (target->isMonster() && source && source->isPlayer() && real < 0) {
		auto& m = static_cast<Monster&>(*target);
		m.provoked = true;
		if (!m.attackTarget) {
			setAttackTarget(m, source->id());
		}
	}
	if (target->health <= 0) {
		creatureDied(*target, source);
	}
}

void Game::addExperience(Player& p, uint64_t amount, Creature* source)
{
	const uint32_t id = p.id();
	amount = m_scripts->callbackGainExperience(p, source, amount);
	Player* pp = getPlayer(id);
	if (!pp || amount == 0) {
		return;
	}
	pp->experience += amount;
	sendAnimatedText(pp->pos, TextColor::Experience, std::to_string(amount));
	const int oldLevel = pp->level;
	while (pp->level < 1000 && pp->experience >= experienceForLevel(pp->level + 1)) {
		++pp->level;
	}
	if (pp->level != oldLevel) {
		recalculateStats(*pp);
		pp->health = pp->maxHealth;
		pp->info.health = 100;
		sendCreatureHealth(*pp);
		sendEffect(pp->pos, m_effects.levelUp);
		sendTextMessage(
		    *pp, "You advanced from level " + std::to_string(oldLevel) + " to level " + std::to_string(pp->level) + ".",
		    MessageType::Event);
		sendPlayerStats(*pp);
		m_scripts->onAdvance(*pp, oldLevel, pp->level);
		return;
	}
	sendPlayerStats(*pp);
}

void Game::creatureDied(Creature& c, Creature* killer)
{
	if (c.isPlayer()) {
		playerDied(static_cast<Player&>(c), killer);
		return;
	}
	if (!c.isMonster()) {
		return;
	}
	auto& m = static_cast<Monster&>(c);
	const uint32_t id = m.id();
	const uint32_t killerId = killer ? killer->id() : 0;
	const std::string name = m.name();
	const Position pos = m.pos;
	const std::shared_ptr<const MonsterType> type = m.type;
	const uint16_t corpseId = type ? type->corpse : 0;
	m_scripts->onDeath(m, killer, corpseId, pos);
	if (Creature* k = killerId ? getCreature(killerId) : nullptr; k && getCreature(id)) {
		m_scripts->onKill(*k, *getCreature(id));
	}
	sendEffect(pos, m_effects.death);
	removeCreature(id);
	if (corpseId && addItem(pos, Item(corpseId))) {
		m_scheduler.schedule(CORPSE_DECAY, [this, pos, corpseId] { removeItem(pos, corpseId); });
	}
	if (Player* p = getPlayer(killerId)) {
		sendTextMessage(*p, "You killed " + name + ".", MessageType::Status);
		if (type) {
			addExperience(*p, uint64_t(type->experience));
		}
	}
}

void Game::playerDied(Player& p, Creature* killer)
{
	const uint32_t id = p.id();
	const uint32_t killerId = killer ? killer->id() : 0;
	const std::string killerName = killer ? killer->name() : std::string("something");
	clearTargetsOn(id);
	setAttackTarget(p, 0);
	m_scripts->onDeath(p, killer, 0, p.pos);
	if (Creature* k = killerId ? getCreature(killerId) : nullptr; k && getPlayer(id)) {
		m_scripts->onKill(*k, *getPlayer(id));
	}
	Player* pp = getPlayer(id);
	if (!pp) {
		return;
	}
	sendEffect(pp->pos, m_effects.death);
	// death penalty: 10% of the experience, which may cost levels
	pp->experience -= pp->experience / 10;
	pp->level = 1;
	while (pp->level < 1000 && pp->experience >= experienceForLevel(pp->level + 1)) {
		++pp->level;
	}
	recalculateStats(*pp);
	pp->health = pp->maxHealth;
	pp->info.health = 100;
	sendTextMessage(*pp, "You are dead. You were killed by " + killerName + ".", MessageType::Warning);
	teleportCreature(*pp, g_map.spawn);
	sendCreatureHealth(*pp);
	sendPlayerStats(*pp);
}

// ---------------------------------------------------------------- attacks

bool Game::hasLineOfSight(const Position& a, const Position& b) const
{
	if (a.z != b.z) {
		return false;
	}
	int x0 = a.x, y0 = a.y;
	const int x1 = b.x, y1 = b.y;
	const int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;
	while (x0 != x1 || y0 != y1) {
		const int e2 = 2 * err;
		if (e2 >= dy) {
			err += dy;
			x0 += sx;
		}
		if (e2 <= dx) {
			err += dx;
			y0 += sy;
		}
		if (x0 == x1 && y0 == y1) {
			break;
		}
		const Tile* t = g_map.getTile({uint16_t(x0), uint16_t(y0), a.z});
		if (!t || t->hasBlockingItem(m_items)) {
			return false;
		}
	}
	return true;
}

bool Game::canReachToAttack(const Creature& a, const Creature& t, int range) const
{
	if (a.pos.z != t.pos.z) {
		return false;
	}
	const int d = chebyshev(a.pos, t.pos);
	if (d < 1 || d > range) {
		return false;
	}
	return d == 1 || hasLineOfSight(a.pos, t.pos);
}

// Players: a level based range plus the weapon; monsters: their attack range.
int Game::attackDamage(Creature& attacker)
{
	if (attacker.isPlayer()) {
		const auto& p = static_cast<Player&>(attacker);
		const int attack = std::max(0, p.bonus.attack);
		return random(2 + p.level, 6 + 2 * p.level) + random(attack / 2, attack);
	}
	if (attacker.isMonster()) {
		const MonsterType& type = *static_cast<Monster&>(attacker).type;
		return random(type.minDamage, type.maxDamage);
	}
	return 0;
}

void Game::doAttack(Creature& attacker, Creature& target)
{
	if (attacker.pos != target.pos) {
		turnCreature(attacker, directionTo(attacker.pos, target.pos));
	}
	if (attacker.isMonster() && chebyshev(attacker.pos, target.pos) > 1) {
		if (const auto missile = static_cast<Monster&>(attacker).type->missile) {
			sendDistanceEffect(attacker.pos, target.pos, *missile);
		}
	}
	int armor = 0, defense = 0;
	if (target.isMonster()) {
		armor = static_cast<Monster&>(target).type->armor;
		defense = static_cast<Monster&>(target).type->defense;
	} else if (target.isPlayer()) {
		const auto& p = static_cast<Player&>(target);
		armor = p.level / 3 + p.bonus.armor;
		defense = p.bonus.defense;
	}
	const bool blocked = random(1, 100) > HIT_CHANCE || random(1, 100) <= std::clamp(defense, 0, MAX_BLOCK_CHANCE);
	const int damage = blocked ? 0 : std::max(0, attackDamage(attacker) - random(0, std::max(0, armor)));
	if (damage <= 0) {
		sendEffect(target.pos, m_effects.block);
		return;
	}
	sendEffect(target.pos, m_effects.hit);
	changeHealth(target, &attacker, -damage);
}

// Asks the onTargetCombat callbacks; a refusal tells a player why nothing happens.
bool Game::canTarget(Creature& attacker, Creature& target)
{
	const uint32_t id = attacker.id();
	if (m_scripts->callbackTargetCombat(attacker, target)) {
		return true;
	}
	if (Player* p = getPlayer(id)) {
		sendTextMessage(*p, "You may not attack this creature.", MessageType::Warning);
	}
	return false;
}

void Game::playerAttack(uint32_t playerId, uint32_t targetId)
{
	Player* p = getPlayer(playerId);
	if (!p) {
		return;
	}
	if (targetId == 0) {
		setAttackTarget(*p, 0);
		return;
	}
	Creature* t = getCreature(targetId);
	std::string error;
	if (!t || !canSee(p->pos, t->pos)) {
		error = "Target not found.";
	} else if (t->isNpc()) {
		error = "You may not attack this creature.";
	} else if (t->isPlayer()) {
		error = "Player versus player combat is disabled.";
	} else if (isProtectionZone(p->pos)) {
		error = "You may not attack while in a protection zone.";
	}
	const bool allowed = error.empty() && canTarget(*p, *t);
	if (!(p = getPlayer(playerId))) {
		return;
	}
	if (!allowed) {
		if (!error.empty()) {
			sendTextMessage(*p, error, MessageType::Warning);
		}
		p->attackTarget = 0;
		auto w = message(ServerOp::AttackTarget); // always tell the client its selection was rejected
		w.add<uint32_t>(0);
		p->send(std::move(w));
		return;
	}
	setAttackTarget(*p, targetId);
}

void Game::playerCombat(Player& p, Clock::time_point t)
{
	if (p.attackTarget) {
		Creature* target = getCreature(p.attackTarget);
		if (!target || target->isDead() || !canSee(p.pos, target->pos) || isProtectionZone(p.pos)) {
			setAttackTarget(p, 0);
		} else if (t >= p.nextAttackAt && canReachToAttack(p, *target, 1)) {
			p.nextAttackAt = t + PLAYER_ATTACK_INTERVAL;
			p.lastCombatAt = t;
			doAttack(p, *target);
		}
	}
	if (t >= p.nextRegenAt) {
		p.nextRegenAt = t + PLAYER_REGEN_INTERVAL;
		if (Player* pp = getPlayer(p.id()); pp && !pp->isDead() && pp->health < pp->maxHealth) {
			changeHealth(*pp, pp, 1 + pp->level / 4);
		}
	}
}

// ---------------------------------------------------------------- monster AI

bool Game::stepToward(Monster& m, const Creature& target)
{
	const int range = m.type->range;
	auto passable = [&](const Position& p) {
		if (!Map::isValidPosition(p)) {
			return false;
		}
		const Tile* t = g_map.getTile(p);
		return t && t->isFree(m_items) && !t->transitionItem() && !(t->flags & TILE_PROTECTION_ZONE);
	};
	auto goal = [&](const Position& p) {
		const int d = chebyshev(p, target.pos);
		return d >= 1 && d <= range && (d == 1 || hasLineOfSight(p, target.pos));
	};
	PathOptions opts;
	opts.maxDistance = CHASE_PATH_DISTANCE;
	opts.maxNodes = 600;
	const auto path = findPath(m.pos, target.pos, goal, passable, opts);
	if (path.empty()) {
		return false;
	}
	return walkCreature(m, path.front());
}

void Game::wander(Monster& m)
{
	const int d = random(0, 3);
	const Position dest = m.pos.moved(static_cast<Direction>(d));
	if (chebyshev(dest, m.home) > m.wanderRadius) {
		walkCreature(m, directionTo(m.pos, m.home));
		return;
	}
	walkCreature(m, static_cast<Direction>(d));
}

// A monster chases its target as far as it goes, but one that ended up further than the leash distance
// from its spawn (or a different floor) is sent back there.
bool Game::returnHomeIfTooFar(Monster& m)
{
	if (m.pos.z == m.home.z && chebyshev(m.pos, m.home) <= m_config.monsterLeashDistance) {
		return false;
	}
	setAttackTarget(m, 0);
	m.provoked = false;
	const uint32_t id = m.id();
	if (!teleportCreature(m, m.home)) {
		log::debug("monster {} could not return to its spawn {}", m.name(), m.home.str());
	}
	return getCreature(id) != nullptr;
}

void Game::monsterThink(Monster& m, Clock::time_point t)
{
	if (t < m.nextThinkAt || m.isDead()) {
		return;
	}
	m.nextThinkAt = t + MONSTER_THINK_INTERVAL;
	if (returnHomeIfTooFar(m)) {
		return;
	}
	dropLostTarget(m);
	if (!m.attackTarget && (!m.type->passive || m.provoked)) {
		if (Player* p = findMonsterTarget(m)) {
			setAttackTarget(m, p->id());
		}
	}
	if (Player* target = m.attackTarget ? getPlayer(m.attackTarget) : nullptr) {
		chaseAndAttack(m, *target, t);
		return;
	}
	if (m.provoked) {
		m.provoked = false;
	}
	if (t >= m.nextWanderAt && t >= m.nextStepAt) {
		m.nextWanderAt = t + std::chrono::milliseconds(random(1500, 4000));
		wander(m);
	}
}

// Targets are kept while they stay in sight: dead, gone, another floor or a protection zone ends the chase.
void Game::dropLostTarget(Monster& m)
{
	if (!m.attackTarget) {
		return;
	}
	const Player* p = getPlayer(m.attackTarget);
	const bool lost = !p || p->isDead() || p->pos.z != m.pos.z || !canSee(m.pos, p->pos) || isProtectionZone(p->pos);
	if (lost) {
		setAttackTarget(m, 0);
	}
}

// Nearest attackable player in view.
Player* Game::findMonsterTarget(Monster& m)
{
	Player* best = nullptr;
	int bestDist = 1000;
	for (Player* p : spectators(m.pos)) {
		if (p->pos.z != m.pos.z || p->isDead() || isProtectionZone(p->pos)) {
			continue;
		}
		const int d = chebyshev(p->pos, m.pos);
		if (d <= m.type->viewRange && d < bestDist) {
			best = p;
			bestDist = d;
		}
	}
	if (best && !m_scripts->callbackTargetCombat(m, *best)) {
		return nullptr;
	}
	return best;
}

void Game::chaseAndAttack(Monster& m, Player& target, Clock::time_point t)
{
	if (canReachToAttack(m, target, m.type->range)) {
		if (t >= m.nextAttackAt) {
			m.nextAttackAt = t + std::chrono::milliseconds(m.type->attackMs);
			doAttack(m, target);
		} else if (chebyshev(m.pos, target.pos) == 1) {
			turnCreature(m, directionTo(m.pos, target.pos));
		}
		return;
	}
	if (t >= m.nextStepAt && !stepToward(m, target)) {
		m.nextStepAt = t + 500ms; // no path right now: retry later
	}
}

} // namespace g2d
