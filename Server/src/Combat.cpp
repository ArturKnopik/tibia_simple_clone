// Combat, monsters, spawns and experience (part of Game).
#include <algorithm>
#include <cctype>
#include <fstream>
#include <nlohmann/json.hpp>

#include "Core/Log.h"
#include "Game.h"
#include "Map/Pathfinding.h"
#include "Map/Viewport.h"
#include "Serialization/JsonManifest.h"
#include "ScriptEngine.h"

namespace g2d {

using json = nlohmann::json;
using namespace std::chrono_literals;

constexpr auto PLAYER_ATTACK_INTERVAL = 1500ms;
constexpr auto MONSTER_THINK_INTERVAL = 200ms;
constexpr auto PLAYER_REGEN_INTERVAL = 2000ms;
constexpr auto CORPSE_DECAY = 30s;
constexpr int MONSTER_LEASH = 12;  // monsters never chase further than this from their spawn point

static std::string lower(std::string s) {
    for (char& c : s) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static int chebyshev(const Position& a, const Position& b) {
    return std::max(std::abs(int(a.x) - int(b.x)), std::abs(int(a.y) - int(b.y)));
}

int Game::random(int lo, int hi) {
    if (hi <= lo) {
        return lo;
    }
    return std::uniform_int_distribution<int>(lo, hi)(rng_);
}

uint64_t Game::experienceForLevel(int level) {
    // level 1: 0, 2: 100, 3: 300, 4: 600, 5: 1000 ...
    const uint64_t l = uint64_t(std::max(1, level));
    return 50 * (l - 1) * l;
}

bool Game::isProtectionZone(const Map& map, const Position& pos) const {
    const Tile* t = map.getTile(pos);
    return t && (t->flags & TILE_PROTECTION_ZONE);
}

const MonsterType* Game::monsterType(const std::string& name) const {
    auto it = monsterTypes_.find(lower(name));
    return it == monsterTypes_.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------- data

namespace {

MonsterType parseMonsterType(const json& m) {
    MonsterType t;
    t.name = m.at("name").get<std::string>().substr(0, 32);
    t.outfit = m.value("outfit", uint16_t(4));
    t.health = std::max(1, m.value("health", 20));
    t.stepMs = std::clamp(m.value("stepMs", 600), 100, 5000);
    t.minDamage = std::max(0, m.value("minDamage", 1));
    t.maxDamage = std::max(t.minDamage, m.value("maxDamage", 5));
    t.attackMs = std::clamp(m.value("attackMs", 2000), 200, 20000);
    t.range = std::clamp(m.value("range", 1), 1, 7);
    t.armor = std::max(0, m.value("armor", 0));
    t.experience = std::max(0, m.value("experience", 10));
    t.viewRange = std::clamp(m.value("viewRange", 6), 1, 8);
    t.corpse = m.value("corpse", uint16_t(0));
    t.passive = m.value("passive", false);
    return t;
}

}  // namespace

bool Game::loadMonsters(std::string& error) {
    monsterTypes_.clear();
    spawns_.clear();
    if (!loadMonsterTypes(error) || !loadSpawns(error)) {
        return false;
    }
    log::info("Loaded {} monster types, {} spawns", monsterTypes_.size(), spawns_.size());
    return true;
}

// Data/monsters.json lists the monster files ("files"); each describes one monster or a "monsters" array.
bool Game::loadMonsterTypes(std::string& error) {
    std::vector<JsonDocument> docs;
    if (!loadJsonManifest(config_.resolve(config_.monstersFile), docs, error)) {
        return false;
    }
    for (const auto& doc : docs) {
        try {
            for (const json* m : jsonElements(doc, "monsters")) {
                MonsterType t = parseMonsterType(*m);
                if (t.corpse && !items_.get(t.corpse)) {
                    log::warn("monster {}: unknown corpse item {}", t.name, t.corpse);
                }
                if (!monsterTypes_.emplace(lower(t.name), t).second) {
                    error = doc.path.string() + ": duplicate monster " + t.name;
                    return false;
                }
            }
        } catch (const std::exception& e) {
            error = doc.path.string() + ": " + e.what();
            return false;
        }
    }
    return true;
}

// The spawn file is optional; spawns with an unknown map or monster are skipped with a warning.
bool Game::loadSpawns(std::string& error) {
    std::ifstream in(config_.resolve(config_.spawnsFile));
    if (!in) {
        log::warn("No spawn file {}", config_.spawnsFile);
        return true;
    }
    const json j = json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.contains("spawns")) {
        error = config_.spawnsFile + ": invalid JSON";
        return false;
    }
    const auto parseSpawn = [](const json& s) {
        Spawn sp;
        sp.map = s.at("map").get<std::string>();
        sp.center = Position{s.at("x").get<uint16_t>(), s.at("y").get<uint16_t>(), s.at("z").get<uint8_t>()};
        sp.radius = std::clamp(s.value("radius", 3), 0, 15);
        sp.monster = s.at("monster").get<std::string>();
        sp.count = std::clamp(s.value("count", 1), 0, 50);
        sp.respawnSec = std::clamp(s.value("respawn", 30), 1, 86400);
        return sp;
    };
    try {
        for (const auto& s : j.at("spawns")) {
            Spawn sp = parseSpawn(s);
            if (!getMap(sp.map)) {
                log::warn("spawn: unknown map '{}'", sp.map);
                continue;
            }
            if (!monsterType(sp.monster)) {
                log::warn("spawn: unknown monster '{}'", sp.monster);
                continue;
            }
            spawns_.push_back(std::move(sp));
        }
    } catch (const std::exception& e) {
        error = config_.spawnsFile + ": " + e.what();
        return false;
    }
    return true;
}

void Game::updateSpawns(Clock::time_point t) {
    if (!config_.spawnMonsters) {
        return;
    }
    for (size_t i = 0; i < spawns_.size(); ++i) {
        Spawn& sp = spawns_[i];
        std::erase_if(sp.alive, [&](uint32_t id) { return getCreature(id) == nullptr; });
        if (int(sp.alive.size()) >= sp.count || t < sp.nextSpawnAt) {
            continue;
        }
        Map* map = getMap(sp.map);
        const bool initial = sp.nextSpawnAt == Clock::time_point{};
        // initial fill spawns everything at once; afterwards one monster per respawn interval
        int toSpawn = initial ? sp.count - int(sp.alive.size()) : 1;
        for (int attempt = 0; attempt < 20 && toSpawn > 0; ++attempt) {
            const int x = int(sp.center.x) + random(-sp.radius, sp.radius), y = int(sp.center.y) + random(-sp.radius, sp.radius);
            if (x < 0 || y < 0) {
                continue;
            }
            const Position p{uint16_t(x), uint16_t(y), sp.center.z};
            const Tile* tile = map->getTile(p);
            if (!map->inBounds(p) || !tile || !tile->isFree(items_) || tile->transitionItem() || isProtectionZone(*map, p)) {
                continue;
            }
            bool playerClose = false;
            for (Player* pl : spectators(*map, p)) {
                if (pl->pos.z == p.z && chebyshev(pl->pos, p) <= 3) {
                    playerClose = true;
                }
            }
            if (playerClose && !initial) {
                continue;
            }
            if (Monster* m = createMonster(sp.monster, sp.map, p)) {
                m->spawnIndex = int(i);
                m->home = sp.center;
                m->wanderRadius = std::max(1, sp.radius);
                sp.alive.push_back(m->id());
                --toSpawn;
            }
        }
        sp.nextSpawnAt = t + std::chrono::seconds(sp.respawnSec);
    }
}

Monster* Game::createMonster(const std::string& typeName, const std::string& mapId, const Position& pos) {
    const MonsterType* type = monsterType(typeName);
    Map* m = getMap(mapId);
    if (!type || !m) {
        return nullptr;
    }
    auto free = findFreePosition(*m, pos, 2);
    if (!free) {
        return nullptr;
    }
    auto mon = std::make_unique<Monster>();
    mon->type = type;
    mon->info.id = nextMonsterId_++;
    mon->info.name = type->name;
    mon->info.type = CreatureType::Monster;
    mon->info.outfit = type->outfit;
    mon->info.stepMs = uint16_t(type->stepMs);
    mon->info.dir = static_cast<Direction>(random(0, 3));
    mon->health = mon->maxHealth = type->health;
    mon->info.health = 100;
    mon->map = m;
    mon->pos = mon->home = *free;
    mon->nextWanderAt = now() + std::chrono::milliseconds(random(500, 3000));
    Monster* raw = mon.get();
    creatures_[raw->id()] = std::move(mon);
    m->getOrCreateTile(raw->pos).addCreature(raw->id());
    m->indexCreature(raw->id(), raw->pos);
    for (Player* s : spectators(*m, raw->pos)) {
        sendCreatureAdd(*s, *raw);
    }
    return raw;
}

// ---------------------------------------------------------------- messages

void Game::sendPlayerStats(Player& p) {
    auto w = message(ServerOp::PlayerStats);
    w.add<uint32_t>(uint32_t(std::max(0, p.health)));
    w.add<uint32_t>(uint32_t(p.maxHealth));
    w.add<uint16_t>(uint16_t(p.level));
    w.add<uint64_t>(p.experience);
    w.add<uint64_t>(experienceForLevel(p.level));
    w.add<uint64_t>(experienceForLevel(p.level + 1));
    p.send(std::move(w));
}

void Game::sendCreatureHealth(Creature& c) {
    for (Player* s : spectators(*c.map, c.pos)) {
        auto w = message(ServerOp::CreatureHealth);
        w.add<uint32_t>(c.id());
        w.addByte(c.info.health);
        s->send(std::move(w));
    }
}

void Game::sendAnimatedText(Map& map, const Position& pos, TextColor color, const std::string& text) {
    for (Player* s : spectators(map, pos)) {
        auto w = message(ServerOp::AnimatedText);
        w.addPosition(pos);
        w.addByte(uint8_t(color));
        w.addString(text.substr(0, 16));
        s->send(std::move(w));
    }
}

void Game::setAttackTarget(Creature& c, uint32_t targetId) {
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

void Game::clearTargetsOn(uint32_t id) {
    for (auto& [cid, c] : creatures_) {
        if (c->attackTarget == id) {
            setAttackTarget(*c, 0);
        }
    }
}

// ---------------------------------------------------------------- health / experience

void Game::changeHealth(Creature& c, Creature* source, int delta) {
    if (c.isNpc() || c.isDead() || delta == 0) {
        return;
    }
    const int before = c.health;
    c.health = std::clamp(c.health + delta, 0, c.maxHealth);
    const int real = c.health - before;
    if (real == 0) {
        return;
    }
    if (real < 0) {
        sendAnimatedText(*c.map, c.pos, c.isPlayer() ? TextColor::PlayerDamage : TextColor::Damage, std::to_string(-real));
    } else if (!source || source != &c) {
        sendAnimatedText(*c.map, c.pos, TextColor::Heal, "+" + std::to_string(real));
    }
    const uint8_t pct = c.healthPercent();
    if (pct != c.info.health) {
        c.info.health = pct;
        sendCreatureHealth(c);
    }
    if (c.isPlayer()) {
        auto& p = static_cast<Player&>(c);
        if (real < 0) {
            p.lastCombatAt = now();
        }
        sendPlayerStats(p);
    }
    if (c.isMonster() && source && source->isPlayer() && real < 0) {
        auto& m = static_cast<Monster&>(c);
        m.provoked = true;
        if (!m.attackTarget) {
            setAttackTarget(m, source->id());
        }
    }
    if (c.health <= 0) {
        creatureDied(c, source);
    }
}

void Game::addExperience(Player& p, uint64_t amount) {
    if (amount == 0) {
        return;
    }
    p.experience += amount;
    sendAnimatedText(*p.map, p.pos, TextColor::Experience, std::to_string(amount));
    const int oldLevel = p.level;
    while (p.level < 1000 && p.experience >= experienceForLevel(p.level + 1)) {
        ++p.level;
    }
    if (p.level != oldLevel) {
        p.maxHealth = maxHealthForLevel(p.level);
        p.health = p.maxHealth;
        p.info.health = 100;
        sendCreatureHealth(p);
        sendEffect(*p.map, p.pos, Effect::Hearts);
        sendTextMessage(p, "You advanced from level " + std::to_string(oldLevel) + " to level " + std::to_string(p.level) + ".",
                        MessageType::Event);
    }
    sendPlayerStats(p);
}

void Game::creatureDied(Creature& c, Creature* killer) {
    if (c.isPlayer()) {
        playerDied(static_cast<Player&>(c), killer);
        return;
    }
    if (!c.isMonster()) {
        return;
    }
    auto& m = static_cast<Monster&>(c);
    const uint32_t id = m.id();
    const std::string name = m.name();
    const std::string mapId = m.map->id;
    const Position pos = m.pos;
    const MonsterType* type = m.type;
    sendEffect(*m.map, pos, Effect::Puff);
    removeCreature(id);
    if (type && type->corpse && addItem(mapId, pos, Item(type->corpse))) {
        decays_.push_back({mapId, pos, type->corpse, now() + CORPSE_DECAY});
    }
    if (killer && killer->isPlayer()) {
        const uint32_t killerId = killer->id();
        auto& p = static_cast<Player&>(*killer);
        sendTextMessage(p, "You killed " + name + ".", MessageType::Status);
        if (type) {
            addExperience(p, uint64_t(type->experience));
        }
        if (Player* pp = getPlayer(killerId)) {
            scripts_->onPlayerKill(*pp, name, id);
        }
    }
}

void Game::playerDied(Player& p, Creature* killer) {
    const uint32_t id = p.id();
    const std::string killerName = killer ? killer->name() : std::string("something");
    clearTargetsOn(id);
    setAttackTarget(p, 0);
    sendEffect(*p.map, p.pos, Effect::Puff);
    // death penalty: 10% of the experience, which may cost levels
    p.experience -= p.experience / 10;
    p.level = 1;
    while (p.level < 1000 && p.experience >= experienceForLevel(p.level + 1)) {
        ++p.level;
    }
    p.maxHealth = maxHealthForLevel(p.level);
    p.health = p.maxHealth;
    p.info.health = 100;
    sendTextMessage(p, "You are dead. You were killed by " + killerName + ".", MessageType::Warning);
    Map* start = getMap(config_.startMap);
    teleportCreature(p, start->id, start->spawn);
    if (Player* pp = getPlayer(id)) {
        sendCreatureHealth(*pp);
        sendPlayerStats(*pp);
        scripts_->onPlayerDeath(*pp, killerName);
    }
}

// ---------------------------------------------------------------- attacks

bool Game::hasLineOfSight(const Map& map, const Position& a, const Position& b) const {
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
        const Tile* t = map.getTile({uint16_t(x0), uint16_t(y0), a.z});
        if (!t || t->hasBlockingItem(items_)) {
            return false;
        }
    }
    return true;
}

bool Game::canReachToAttack(const Creature& a, const Creature& t, int range) const {
    if (a.map != t.map || a.pos.z != t.pos.z) {
        return false;
    }
    const int d = chebyshev(a.pos, t.pos);
    if (d < 1 || d > range) {
        return false;
    }
    return d == 1 || hasLineOfSight(*a.map, a.pos, t.pos);
}

void Game::doAttack(Creature& attacker, Creature& target) {
    if (attacker.pos != target.pos) {
        turnCreature(attacker, directionTo(attacker.pos, target.pos));
    }
    int damage = 0, armor = 0;
    if (attacker.isPlayer()) {
        const int lvl = static_cast<Player&>(attacker).level;
        damage = random(2 + lvl, 6 + 2 * lvl);
    } else if (attacker.isMonster()) {
        const auto* type = static_cast<Monster&>(attacker).type;
        damage = random(type->minDamage, type->maxDamage);
    }
    if (target.isMonster()) {
        armor = static_cast<Monster&>(target).type->armor;
    } else if (target.isPlayer()) {
        armor = static_cast<Player&>(target).level / 3;
    }
    const bool hit = random(1, 100) <= 85;
    damage = hit ? std::max(0, damage - random(0, armor)) : 0;
    if (damage <= 0) {
        sendEffect(*target.map, target.pos, Effect::Block);
        return;
    }
    sendEffect(*target.map, target.pos, Effect::Blood);
    changeHealth(target, &attacker, -damage);
}

void Game::playerAttack(uint32_t playerId, uint32_t targetId) {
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
    if (!t || t->map != p->map || !canSee(p->pos, t->pos)) {
        error = "Target not found.";
    } else if (t->isNpc()) {
        error = "You may not attack this creature.";
    } else if (t->isPlayer()) {
        error = "Player versus player combat is disabled.";
    } else if (isProtectionZone(*p->map, p->pos)) {
        error = "You may not attack while in a protection zone.";
    }
    if (!error.empty()) {
        sendTextMessage(*p, error, MessageType::Warning);
        p->attackTarget = 0;
        auto w = message(ServerOp::AttackTarget);  // always tell the client its selection was rejected
        w.add<uint32_t>(0);
        p->send(std::move(w));
        return;
    }
    setAttackTarget(*p, targetId);
}

void Game::playerCombat(Player& p, Clock::time_point t) {
    if (p.attackTarget) {
        Creature* target = getCreature(p.attackTarget);
        if (!target || target->isDead() || target->map != p.map || !canSee(p.pos, target->pos) || isProtectionZone(*p.map, p.pos)) {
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

bool Game::stepToward(Monster& m, const Creature& target) {
    const int range = m.type->range;
    const Map& map = *m.map;
    auto passable = [&](const Position& p) {
        if (!map.inBounds(p) || chebyshev(p, m.home) > MONSTER_LEASH) {
            return false;
        }
        const Tile* t = map.getTile(p);
        return t && t->isFree(items_) && !t->transitionItem() && !(t->flags & TILE_PROTECTION_ZONE);
    };
    auto goal = [&](const Position& p) {
        const int d = chebyshev(p, target.pos);
        return d >= 1 && d <= range && (d == 1 || hasLineOfSight(map, p, target.pos));
    };
    PathOptions opts;
    opts.maxDistance = MONSTER_LEASH + 2;
    opts.maxNodes = 600;
    const auto path = findPath(m.pos, target.pos, goal, passable, opts);
    if (path.empty()) {
        return false;
    }
    return walkCreature(m, path.front());
}

void Game::wander(Monster& m) {
    const int d = random(0, 3);
    const Position dest = m.pos.moved(static_cast<Direction>(d));
    if (chebyshev(dest, m.home) > m.wanderRadius) {
        walkCreature(m, directionTo(m.pos, m.home));
        return;
    }
    walkCreature(m, static_cast<Direction>(d));
}

void Game::monsterThink(Monster& m, Clock::time_point t) {
    if (t < m.nextThinkAt || m.isDead()) {
        return;
    }
    m.nextThinkAt = t + MONSTER_THINK_INTERVAL;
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

// Drops targets that left, died, fled into a protection zone or got out of reach.
void Game::dropLostTarget(Monster& m) {
    if (!m.attackTarget) {
        return;
    }
    const MonsterType& type = *m.type;
    const Player* p = getPlayer(m.attackTarget);
    const bool lost = !p || p->isDead() || p->map != m.map || p->pos.z != m.pos.z || chebyshev(p->pos, m.pos) > type.viewRange + 2 ||
                      isProtectionZone(*p->map, p->pos) || chebyshev(p->pos, m.home) > MONSTER_LEASH + type.range;
    if (lost) {
        setAttackTarget(m, 0);
    }
}

// Nearest attackable player in view and within the leash of the monster's home.
Player* Game::findMonsterTarget(Monster& m) {
    Player* best = nullptr;
    int bestDist = 1000;
    for (Player* p : spectators(*m.map, m.pos)) {
        if (p->pos.z != m.pos.z || p->isDead() || isProtectionZone(*p->map, p->pos)) {
            continue;
        }
        const int d = chebyshev(p->pos, m.pos);
        if (d <= m.type->viewRange && d < bestDist && chebyshev(p->pos, m.home) <= MONSTER_LEASH) {
            best = p;
            bestDist = d;
        }
    }
    return best;
}

void Game::chaseAndAttack(Monster& m, Player& target, Clock::time_point t) {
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
        m.nextStepAt = t + 500ms;  // no path right now: retry later
    }
}

}  // namespace g2d
