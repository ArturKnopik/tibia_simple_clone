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

static std::string lower(std::string text)
{
	for (char& character : text) {
		character = char(std::tolower(static_cast<unsigned char>(character)));
	}
	return text;
}

static int chebyshev(const Position& from, const Position& to)
{
	return std::max(std::abs(int(from.x) - int(to.x)), std::abs(int(from.y) - int(to.y)));
}

int Game::random(int minimum, int maximum)
{
	if (maximum <= minimum) {
		return minimum;
	}
	return std::uniform_int_distribution<int>(minimum, maximum)(m_random);
}

uint64_t Game::experienceForLevel(int level)
{
	// level 1: 0, 2: 100, 3: 300, 4: 600, 5: 1000 ...
	const uint64_t levelValue = uint64_t(std::max(1, level));
	return 50 * (levelValue - 1) * levelValue;
}

bool Game::isProtectionZone(const Position& position) const
{
	const Tile* tile = g_map.getTile(position);
	return tile && (tile->flags & TILE_PROTECTION_ZONE);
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
	auto found = m_monsterTypes.find(lower(name));
	return found == m_monsterTypes.end() ? nullptr : found->second.get();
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
		const Position position{uint16_t(x), uint16_t(y), spawn.center.z};
		const Tile* tile = g_map.getTile(position);
		if (!Map::isValidPosition(position) || !tile || !tile->isFree(m_items) || tile->transitionItem() ||
		    isProtectionZone(position)) {
			continue;
		}
		bool playerClose = false;
		for (Player* player : spectators(position)) {
			if (player->position.z == position.z && chebyshev(player->position, position) <= 3) {
				playerClose = true;
			}
		}
		if (!playerClose || initial) {
			return position;
		}
	}
	return std::nullopt;
}

// The first pass fills every spawn; afterwards one missing monster per spawn and respawn interval comes back.
void Game::updateSpawns(Clock::time_point now)
{
	if (!m_config.spawnMonsters) {
		return;
	}
	for (size_t i = 0; i < m_spawns.size(); ++i) {
		Spawn& spawn = m_spawns[i];
		bool missing = false;
		for (Spawn::Entry& entry : spawn.monsters) {
			std::erase_if(entry.alive, [&](uint32_t id) { return getCreature(id) == nullptr; });
			missing = missing || int(entry.alive.size()) < entry.count;
		}
		if (!missing || now < spawn.nextSpawnAt) {
			continue;
		}
		const bool initial = spawn.nextSpawnAt == Clock::time_point{};
		int budget = initial ? INT32_MAX : 1;
		for (Spawn::Entry& entry : spawn.monsters) {
			while (budget > 0 && int(entry.alive.size()) < entry.count) {
				const auto position = spawnPosition(spawn, initial);
				Monster* monster = position ? createMonster(entry.monster, *position) : nullptr;
				if (!monster) {
					break;
				}
				monster->spawnIndex = int(i);
				monster->home = spawn.center;
				monster->wanderRadius = std::max(1, spawn.radius);
				entry.alive.push_back(monster->id());
				--budget;
			}
		}
		spawn.nextSpawnAt = now + std::chrono::seconds(spawn.respawnSeconds);
	}
}

Monster* Game::createMonster(const std::string& typeName, const Position& position)
{
	const auto found = m_monsterTypes.find(lower(typeName));
	if (found == m_monsterTypes.end()) {
		return nullptr;
	}
	auto free = findFreePosition(position, 2);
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
	mon->info.stepMilliseconds = uint16_t(type->stepMilliseconds);
	mon->info.direction = static_cast<Direction>(random(0, 3));
	mon->health = mon->maxHealth = type->health;
	mon->info.health = 100;
	mon->home = *free;
	mon->events = type->events;
	mon->nextWanderAt = now() + std::chrono::milliseconds(random(500, 3000));
	Monster* raw = mon.get();
	m_creatures[raw->id()] = std::move(mon);
	placeCreature(*raw, *free);
	for (Player* spectator : spectators(raw->position)) {
		sendCreatureAdd(*spectator, *raw);
	}
	return raw;
}

// ---------------------------------------------------------------- messages

void Game::sendPlayerStats(Player& player)
{
	auto outgoingMessage = message(ServerOp::PlayerStats);
	outgoingMessage.add<uint32_t>(uint32_t(std::max(0, player.health)));
	outgoingMessage.add<uint32_t>(uint32_t(player.maxHealth));
	outgoingMessage.add<uint16_t>(uint16_t(player.level));
	outgoingMessage.add<uint64_t>(player.experience);
	outgoingMessage.add<uint64_t>(experienceForLevel(player.level));
	outgoingMessage.add<uint64_t>(experienceForLevel(player.level + 1));
	const auto clamp16 = [](int value) { return uint16_t(int16_t(std::clamp(value, -32768, 32767))); };
	outgoingMessage.add<uint16_t>(clamp16(player.bonus.attack));
	outgoingMessage.add<uint16_t>(clamp16(player.bonus.defense));
	outgoingMessage.add<uint16_t>(clamp16(player.level / 3 + player.bonus.armor));
	outgoingMessage.add<uint16_t>(clamp16(player.bonus.speed));
	player.send(std::move(outgoingMessage));
}

void Game::sendCreatureHealth(Creature& creature)
{
	for (Player* spectator : spectators(creature.position)) {
		auto outgoingMessage = message(ServerOp::CreatureHealth);
		outgoingMessage.add<uint32_t>(creature.id());
		outgoingMessage.addByte(creature.info.health);
		spectator->send(std::move(outgoingMessage));
	}
}

void Game::sendAnimatedText(const Position& position, TextColor color, const std::string& text)
{
	for (Player* spectator : spectators(position)) {
		auto outgoingMessage = message(ServerOp::AnimatedText);
		outgoingMessage.addPosition(position);
		outgoingMessage.addByte(uint8_t(color));
		outgoingMessage.addString(text.substr(0, 16));
		spectator->send(std::move(outgoingMessage));
	}
}

void Game::setAttackTarget(Creature& creature, uint32_t targetId)
{
	if (creature.attackTarget == targetId) {
		return;
	}
	creature.attackTarget = targetId;
	if (creature.isPlayer()) {
		auto outgoingMessage = message(ServerOp::AttackTarget);
		outgoingMessage.add<uint32_t>(targetId);
		static_cast<Player&>(creature).send(std::move(outgoingMessage));
	}
}

void Game::targetLost(Player& player)
{
	setAttackTarget(player, 0);
	sendTextMessage(player, "Target lost.");
}

void Game::loseTargetsOutOfSight(Creature& moved, const std::vector<Player*>& oldSpectators)
{
	for (Player* spectator : oldSpectators) {
		if (spectator != &moved && spectator->attackTarget == moved.id() &&
		    !canSee(spectator->position, moved.position)) {
			targetLost(*spectator);
		}
	}
	if (moved.isPlayer() && moved.attackTarget) {
		const Creature* target = getCreature(moved.attackTarget);
		if (!target || !canSee(moved.position, target->position)) {
			targetLost(static_cast<Player&>(moved));
		}
	}
}

void Game::clearTargetsOn(uint32_t id)
{
	for (auto& [cid, creature] : m_creatures) {
		if (creature->attackTarget == id) {
			setAttackTarget(*creature, 0);
		}
	}
}

// ---------------------------------------------------------------- health / experience

void Game::changeHealth(Creature& creature, Creature* source, int delta)
{
	if (creature.isNpc() || creature.isDead() || delta == 0) {
		return;
	}
	const uint32_t id = creature.id();
	const uint32_t sourceId = source ? source->id() : 0;
	delta = m_scripts->onHealthChange(creature, source, delta); // healthchange creature events may change the amount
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
		sendAnimatedText(target->position, target->isPlayer() ? TextColor::PlayerDamage : TextColor::Damage,
		                 std::to_string(-real));
	} else if (!source || source != target) {
		sendAnimatedText(target->position, TextColor::Heal, "+" + std::to_string(real));
	}
	const uint8_t healthPercent = target->healthPercent();
	if (healthPercent != target->info.health) {
		target->info.health = healthPercent;
		sendCreatureHealth(*target);
	}
	if (target->isPlayer()) {
		auto& player = static_cast<Player&>(*target);
		if (real < 0) {
			player.lastCombatAt = now();
		}
		sendPlayerStats(player);
	}
	if (target->isMonster() && source && source->isPlayer() && real < 0) {
		auto& monster = static_cast<Monster&>(*target);
		monster.provoked = true;
		if (!monster.attackTarget) {
			setAttackTarget(monster, source->id());
		}
	}
	if (target->health <= 0) {
		creatureDied(*target, source);
	}
}

void Game::addExperience(Player& player, uint64_t amount, Creature* source)
{
	const uint32_t id = player.id();
	amount = m_scripts->callbackGainExperience(player, source, amount);
	Player* livingPlayer = getPlayer(id);
	if (!livingPlayer || amount == 0) {
		return;
	}
	livingPlayer->experience += amount;
	sendAnimatedText(livingPlayer->position, TextColor::Experience, std::to_string(amount));
	const int oldLevel = livingPlayer->level;
	while (livingPlayer->level < 1000 && livingPlayer->experience >= experienceForLevel(livingPlayer->level + 1)) {
		++livingPlayer->level;
	}
	if (livingPlayer->level != oldLevel) {
		recalculateStats(*livingPlayer);
		livingPlayer->health = livingPlayer->maxHealth;
		livingPlayer->info.health = 100;
		sendCreatureHealth(*livingPlayer);
		sendEffect(livingPlayer->position, m_effects.levelUp);
		sendTextMessage(*livingPlayer,
		                "You advanced from level " + std::to_string(oldLevel) + " to level " +
		                    std::to_string(livingPlayer->level) + ".",
		                MessageType::Event);
		sendPlayerStats(*livingPlayer);
		m_scripts->onAdvance(*livingPlayer, oldLevel, livingPlayer->level);
		return;
	}
	sendPlayerStats(*livingPlayer);
}

void Game::creatureDied(Creature& creature, Creature* killer)
{
	if (creature.isPlayer()) {
		playerDied(static_cast<Player&>(creature), killer);
		return;
	}
	if (!creature.isMonster()) {
		return;
	}
	auto& monster = static_cast<Monster&>(creature);
	const uint32_t id = monster.id();
	const uint32_t killerId = killer ? killer->id() : 0;
	const std::string name = monster.name();
	const Position position = monster.position;
	const std::shared_ptr<const MonsterType> type = monster.type;
	const uint16_t corpseId = type ? type->corpse : 0;
	m_scripts->onDeath(monster, killer, corpseId, position);
	if (Creature* killingCreature = killerId ? getCreature(killerId) : nullptr; killingCreature && getCreature(id)) {
		m_scripts->onKill(*killingCreature, *getCreature(id));
	}
	sendEffect(position, m_effects.death);
	removeCreature(id);
	if (corpseId && addItem(position, Item(corpseId))) {
		m_scheduler.schedule(CORPSE_DECAY, [this, position, corpseId] { removeItem(position, corpseId); });
	}
	if (Player* player = getPlayer(killerId)) {
		sendTextMessage(*player, "You killed " + name + ".", MessageType::Status);
		if (type) {
			addExperience(*player, uint64_t(type->experience));
		}
	}
}

void Game::playerDied(Player& player, Creature* killer)
{
	const uint32_t id = player.id();
	const uint32_t killerId = killer ? killer->id() : 0;
	const std::string killerName = killer ? killer->name() : std::string("something");
	clearTargetsOn(id);
	setAttackTarget(player, 0);
	m_scripts->onDeath(player, killer, 0, player.position);
	if (Creature* killingCreature = killerId ? getCreature(killerId) : nullptr; killingCreature && getPlayer(id)) {
		m_scripts->onKill(*killingCreature, *getPlayer(id));
	}
	Player* livingPlayer = getPlayer(id);
	if (!livingPlayer) {
		return;
	}
	sendEffect(livingPlayer->position, m_effects.death);
	// death penalty: 10% of the experience, which may cost levels
	livingPlayer->experience -= livingPlayer->experience / 10;
	livingPlayer->level = 1;
	while (livingPlayer->level < 1000 && livingPlayer->experience >= experienceForLevel(livingPlayer->level + 1)) {
		++livingPlayer->level;
	}
	recalculateStats(*livingPlayer);
	livingPlayer->health = livingPlayer->maxHealth;
	livingPlayer->info.health = 100;
	sendTextMessage(*livingPlayer, "You are dead. You were killed by " + killerName + ".", MessageType::Warning);
	teleportCreature(*livingPlayer, g_map.spawn);
	sendCreatureHealth(*livingPlayer);
	sendPlayerStats(*livingPlayer);
}

// ---------------------------------------------------------------- attacks

bool Game::hasLineOfSight(const Position& from, const Position& to) const
{
	if (from.z != to.z) {
		return false;
	}
	int currentX = from.x, currentY = from.y;
	const int targetX = to.x, targetY = to.y;
	const int deltaX = std::abs(targetX - currentX), deltaY = -std::abs(targetY - currentY),
	          stepX = currentX < targetX ? 1 : -1, stepY = currentY < targetY ? 1 : -1;
	int error = deltaX + deltaY;
	while (currentX != targetX || currentY != targetY) {
		const int doubledError = 2 * error;
		if (doubledError >= deltaY) {
			error += deltaY;
			currentX += stepX;
		}
		if (doubledError <= deltaX) {
			error += deltaX;
			currentY += stepY;
		}
		if (currentX == targetX && currentY == targetY) {
			break;
		}
		const Tile* tile = g_map.getTile({uint16_t(currentX), uint16_t(currentY), from.z});
		if (!tile || tile->hasBlockingItem(m_items)) {
			return false;
		}
	}
	return true;
}

bool Game::canReachToAttack(const Creature& attacker, const Creature& target, int range) const
{
	if (attacker.position.z != target.position.z) {
		return false;
	}
	const int distance = chebyshev(attacker.position, target.position);
	if (distance < 1 || distance > range) {
		return false;
	}
	return distance == 1 || hasLineOfSight(attacker.position, target.position);
}

// Players: a level based range plus the weapon; monsters: their attack range.
int Game::attackDamage(Creature& attacker)
{
	if (attacker.isPlayer()) {
		const auto& player = static_cast<Player&>(attacker);
		const int attack = std::max(0, player.bonus.attack);
		return random(2 + player.level, 6 + 2 * player.level) + random(attack / 2, attack);
	}
	if (attacker.isMonster()) {
		const MonsterType& type = *static_cast<Monster&>(attacker).type;
		return random(type.minDamage, type.maxDamage);
	}
	return 0;
}

void Game::doAttack(Creature& attacker, Creature& target)
{
	if (attacker.position != target.position) {
		turnCreature(attacker, directionTo(attacker.position, target.position));
	}
	if (attacker.isMonster() && chebyshev(attacker.position, target.position) > 1) {
		if (const auto missile = static_cast<Monster&>(attacker).type->missile) {
			sendDistanceEffect(attacker.position, target.position, *missile);
		}
	}
	int armor = 0, defense = 0;
	if (target.isMonster()) {
		armor = static_cast<Monster&>(target).type->armor;
		defense = static_cast<Monster&>(target).type->defense;
	} else if (target.isPlayer()) {
		const auto& player = static_cast<Player&>(target);
		armor = player.level / 3 + player.bonus.armor;
		defense = player.bonus.defense;
	}
	const bool blocked = random(1, 100) > HIT_CHANCE || random(1, 100) <= std::clamp(defense, 0, MAX_BLOCK_CHANCE);
	const int damage = blocked ? 0 : std::max(0, attackDamage(attacker) - random(0, std::max(0, armor)));
	if (damage <= 0) {
		sendEffect(target.position, m_effects.block);
		return;
	}
	sendEffect(target.position, m_effects.hit);
	changeHealth(target, &attacker, -damage);
}

// Asks the onTargetCombat callbacks; a refusal tells a player why nothing happens.
bool Game::canTarget(Creature& attacker, Creature& target)
{
	const uint32_t id = attacker.id();
	if (m_scripts->callbackTargetCombat(attacker, target)) {
		return true;
	}
	if (Player* player = getPlayer(id)) {
		sendTextMessage(*player, "You may not attack this creature.", MessageType::Warning);
	}
	return false;
}

void Game::playerAttack(uint32_t playerId, uint32_t targetId)
{
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	if (targetId == 0) {
		setAttackTarget(*player, 0);
		return;
	}
	Creature* target = getCreature(targetId);
	std::string error;
	// the client can only point at a creature it was sent and still sees
	if (!target || !player->knownCreatures.contains(targetId) || !canSee(player->position, target->position)) {
		error = "Target not found.";
	} else if (target->isNpc()) {
		error = "You may not attack this creature.";
	} else if (target->isPlayer()) {
		error = "Player versus player combat is disabled.";
	} else if (isProtectionZone(player->position)) {
		error = "You may not attack while in a protection zone.";
	}
	const bool allowed = error.empty() && canTarget(*player, *target);
	if (!(player = getPlayer(playerId))) {
		return;
	}
	if (!allowed) {
		if (!error.empty()) {
			sendTextMessage(*player, error, MessageType::Warning);
		}
		player->attackTarget = 0;
		auto outgoingMessage = message(ServerOp::AttackTarget); // always tell the client its selection was rejected
		outgoingMessage.add<uint32_t>(0);
		player->send(std::move(outgoingMessage));
		return;
	}
	setAttackTarget(*player, targetId);
}

void Game::playerCombat(Player& player, Clock::time_point now)
{
	if (player.attackTarget) {
		Creature* target = getCreature(player.attackTarget);
		if (!target || target->isDead() || isProtectionZone(player.position)) {
			setAttackTarget(player, 0);
		} else if (!canSee(player.position, target->position)) {
			targetLost(player);
		} else if (now >= player.nextAttackAt && canReachToAttack(player, *target, 1)) {
			player.nextAttackAt = now + PLAYER_ATTACK_INTERVAL;
			player.lastCombatAt = now;
			doAttack(player, *target);
		}
	}
	if (now >= player.nextRegenAt) {
		player.nextRegenAt = now + PLAYER_REGEN_INTERVAL;
		if (Player* livingPlayer = getPlayer(player.id());
		    livingPlayer && !livingPlayer->isDead() && livingPlayer->health < livingPlayer->maxHealth) {
			changeHealth(*livingPlayer, livingPlayer, 1 + livingPlayer->level / 4);
		}
	}
}

// ---------------------------------------------------------------- monster AI

bool Game::stepToward(Monster& monster, const Creature& target)
{
	const int range = monster.type->range;
	auto passable = [&](const Position& position) {
		if (!Map::isValidPosition(position)) {
			return false;
		}
		const Tile* tile = g_map.getTile(position);
		return tile && tile->isFree(m_items) && !tile->transitionItem() && !(tile->flags & TILE_PROTECTION_ZONE);
	};
	auto goal = [&](const Position& position) {
		const int distance = chebyshev(position, target.position);
		return distance >= 1 && distance <= range && (distance == 1 || hasLineOfSight(position, target.position));
	};
	PathOptions options;
	options.maxDistance = CHASE_PATH_DISTANCE;
	options.maxNodes = 600;
	const auto path = findPath(monster.position, target.position, goal, passable, options);
	if (path.empty()) {
		return false;
	}
	return walkCreature(monster, path.front());
}

void Game::wander(Monster& monster)
{
	const int directionIndex = random(0, 3);
	const Position destination = monster.position.moved(static_cast<Direction>(directionIndex));
	if (chebyshev(destination, monster.home) > monster.wanderRadius) {
		walkCreature(monster, directionTo(monster.position, monster.home));
		return;
	}
	walkCreature(monster, static_cast<Direction>(directionIndex));
}

// A monster chases its target as far as it goes, but one that ended up further than the leash distance
// from its spawn (or a different floor) is sent back there.
bool Game::returnHomeIfTooFar(Monster& monster)
{
	if (monster.position.z == monster.home.z &&
	    chebyshev(monster.position, monster.home) <= m_config.monsterLeashDistance) {
		return false;
	}
	setAttackTarget(monster, 0);
	monster.provoked = false;
	const uint32_t id = monster.id();
	if (!teleportCreature(monster, monster.home)) {
		log::debug("monster {} could not return to its spawn {}", monster.name(), monster.home.str());
	}
	return getCreature(id) != nullptr;
}

void Game::monsterThink(Monster& monster, Clock::time_point now)
{
	if (now < monster.nextThinkAt || monster.isDead()) {
		return;
	}
	monster.nextThinkAt = now + MONSTER_THINK_INTERVAL;
	if (returnHomeIfTooFar(monster)) {
		return;
	}
	dropLostTarget(monster);
	if (!monster.attackTarget && (!monster.type->passive || monster.provoked)) {
		if (Player* player = findMonsterTarget(monster)) {
			setAttackTarget(monster, player->id());
		}
	}
	if (Player* target = monster.attackTarget ? getPlayer(monster.attackTarget) : nullptr) {
		chaseAndAttack(monster, *target, now);
		return;
	}
	if (monster.provoked) {
		monster.provoked = false;
	}
	if (now >= monster.nextWanderAt && now >= monster.nextStepAt) {
		monster.nextWanderAt = now + std::chrono::milliseconds(random(1500, 4000));
		wander(monster);
	}
}

// Targets are kept while they stay in sight: dead, gone, another floor or a protection zone ends the chase.
void Game::dropLostTarget(Monster& monster)
{
	if (!monster.attackTarget) {
		return;
	}
	const Player* player = getPlayer(monster.attackTarget);
	const bool lost = !player || player->isDead() || player->position.z != monster.position.z ||
	                  !canSee(monster.position, player->position) || isProtectionZone(player->position);
	if (lost) {
		setAttackTarget(monster, 0);
	}
}

// Nearest attackable player in view.
Player* Game::findMonsterTarget(Monster& monster)
{
	Player* best = nullptr;
	int bestDistance = 1000;
	for (Player* player : spectators(monster.position)) {
		if (player->position.z != monster.position.z || player->isDead() || isProtectionZone(player->position)) {
			continue;
		}
		const int distance = chebyshev(player->position, monster.position);
		if (distance <= monster.type->viewRange && distance < bestDistance) {
			best = player;
			bestDistance = distance;
		}
	}
	if (best && !m_scripts->callbackTargetCombat(monster, *best)) {
		return nullptr;
	}
	return best;
}

void Game::chaseAndAttack(Monster& monster, Player& target, Clock::time_point now)
{
	if (canReachToAttack(monster, target, monster.type->range)) {
		if (now >= monster.nextAttackAt) {
			monster.nextAttackAt = now + std::chrono::milliseconds(monster.type->attackMilliseconds);
			doAttack(monster, target);
		} else if (chebyshev(monster.position, target.position) == 1) {
			turnCreature(monster, directionTo(monster.position, target.position));
		}
		return;
	}
	if (now >= monster.nextStepAt && !stepToward(monster, target)) {
		monster.nextStepAt = now + 500ms; // no path right now: retry later
	}
}

} // namespace g2d
