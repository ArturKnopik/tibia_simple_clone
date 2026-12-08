#include "Game.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

#include "Core/Log.h"
#include "Map/Viewport.h"
#include "ScriptEngine.h"
#include "Serialization/MapIO.h"

namespace g2d {

namespace asio = boost::asio;
using json = nlohmann::json;

constexpr auto TICK = std::chrono::milliseconds(50);

Game::Game(asio::io_context& io, ServerConfig config)
    : io_(io), tickTimer_(io), config_(std::move(config)), scripts_(std::make_unique<ScriptEngine>(*this)) {}

Game::~Game() = default;

bool Game::init(std::string& error) {
    if (!items_.load(config_.resolve(config_.itemsFile), error)) {
        return false;
    }
    log::info("Loaded {} item types (hash {:08x})", items_.all().size(), items_.hash());
    std::vector<std::pair<std::string, std::string>> mapScripts;
    for (auto& rel : config_.maps) {
        auto map = std::make_unique<Map>();
        if (!loadMap(config_.resolve(rel), *map, items_, error)) {
            return false;
        }
        if (maps_.count(map->id)) {
            error = "duplicate map id " + map->id;
            return false;
        }
        log::info("Loaded map '{}' ({}x{}, {} tiles) from {}", map->id, map->width, map->height, map->tileCount(), rel);
        if (!map->script.empty()) {
            mapScripts.emplace_back(map->id, map->script);
        }
        maps_[map->id] = std::move(map);
    }
    if (!maps_.count(config_.startMap)) {
        error = "start map '" + config_.startMap + "' not loaded";
        return false;
    }
    // validate transitions so broken map data is reported at startup
    for (auto& [id, map] : maps_) {
        map->forEachTile([&](const Tile& t) {
            for (auto& it : t.items()) {
                if (!it.transition) {
                    continue;
                }
                const Map* dm = it.transition->destMap.empty() ? map.get() : getMap(it.transition->destMap);
                const Tile* dt = dm ? dm->getTile(it.transition->dest) : nullptr;
                if (!dm || !dt || !dt->isWalkable(items_)) {
                    log::warn("Map '{}' {}: transition target {}:{} is not walkable", id, t.position().str(),
                              it.transition->destMap.empty() ? id : it.transition->destMap, it.transition->dest.str());
                }
            }
        });
    }
    if (!loadMonsters(error)) {
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(config_.resolve(config_.playersDir), ec);
    scripts_->load(config_.resolve(config_.luaDir), mapScripts);
    return true;
}

void Game::start() {
    running_ = true;
    scripts_->onStartup();
    updateSpawns(now());
    scheduleTick();
}

void Game::shutdown() {
    running_ = false;
    tickTimer_.cancel();
    for (Player* p : players()) {
        savePlayer(*p);
        if (p->sink) {
            p->sink->kick("Server shutting down");
        }
    }
}

void Game::scheduleTick() {
    if (!running_) {
        return;
    }
    tickTimer_.expires_after(TICK);
    tickTimer_.async_wait([this](boost::system::error_code ec) {
        if (ec || !running_) {
            return;
        }
        tick();
        scheduleTick();
    });
}

void Game::tick() {
    const auto t = now();
    processFloorSteps(t);
    processPendingWalks(t);
    for (Player* p : players()) {
        playerCombat(*p, t);
    }
    thinkMonsters(t);
    if (t >= nextSpawnCheck_) {
        nextSpawnCheck_ = t + std::chrono::seconds(1);
        updateSpawns(t);
        processDecays(t);
    }
    thinkNpcs(t);
    scripts_->tick(t);
}

// Floor steps (stairs, holes) start once the walk onto the stairs tile has been animated.
void Game::processFloorSteps(TimePoint t) {
    std::vector<uint32_t> ids;
    for (auto& [id, c] : creatures_) {
        if (c->pendingFloorStep) {
            ids.push_back(id);
        }
    }
    std::sort(ids.begin(), ids.end());
    for (uint32_t id : ids) {
        Creature* c = getCreature(id);
        if (!c || !c->pendingFloorStep || t < c->nextStepAt) {
            continue;
        }
        const auto [expected, dest] = *c->pendingFloorStep;
        c->pendingFloorStep.reset();
        if (c->pos != expected) {
            continue;  // moved by a script meanwhile
        }
        if (!floorStep(*c, dest) && c->isPlayer()) {
            sendTextMessage(static_cast<Player&>(*c), "The passage is blocked.", MessageType::Warning);
        }
    }
}

// A walk key pressed during the previous step is executed as soon as the step ends.
void Game::processPendingWalks(TimePoint t) {
    for (Player* p : players()) {
        if (p->pendingWalk && t >= p->nextStepAt && !p->pendingFloorStep) {
            const Direction d = *p->pendingWalk;
            p->pendingWalk.reset();
            playerWalk(p->id(), d);
        }
    }
}

void Game::thinkMonsters(TimePoint t) {
    for (uint32_t id : monsterIds()) {
        Creature* c = getCreature(id);
        if (c && c->isMonster()) {
            monsterThink(static_cast<Monster&>(*c), t);
        }
    }
}

// Removes corpses (and other decaying items) whose time is up.
void Game::processDecays(TimePoint t) {
    for (size_t i = 0; i < decays_.size();) {
        if (decays_[i].at > t) {
            ++i;
            continue;
        }
        const Decay d = decays_[i];
        decays_.erase(decays_.begin() + std::ptrdiff_t(i));
        removeItem(d.map, d.pos, d.typeId);
    }
}

void Game::thinkNpcs(TimePoint t) {
    for (uint32_t id : npcIds()) {
        Creature* c = getCreature(id);
        if (!c || !c->isNpc()) {
            continue;
        }
        auto* n = static_cast<Npc*>(c);
        if (t >= n->nextThinkAt) {
            n->nextThinkAt = t + std::chrono::milliseconds(1000);
            scripts_->onNpcThink(*n);
        }
    }
}

// ---------------------------------------------------------------- accounts / login

bool Game::claimAccount(const std::string& login) {
    return onlineAccounts_.insert(login).second;
}
void Game::releaseAccount(const std::string& login) {
    onlineAccounts_.erase(login);
}

bool Game::loadPlayer(Player& p, std::string& mapId) {
    std::ifstream in(config_.resolve(config_.playersDir) / (p.name() + ".json"));
    if (!in) {
        return false;
    }
    json j = json::parse(in, nullptr, false);
    if (j.is_discarded()) {
        return false;
    }
    try {
        mapId = j.at("map").get<std::string>();
        p.pos = Position{j.at("x").get<uint16_t>(), j.at("y").get<uint16_t>(), j.at("z").get<uint8_t>()};
        uint8_t d = j.value("dir", uint8_t(2));
        if (isValidDirection(d)) {
            p.info.dir = static_cast<Direction>(d);
        }
        for (auto& [k, v] : j.value("storage", json::object()).items()) {
            p.storage[k] = v.get<int64_t>();
        }
        p.experience = j.value("experience", uint64_t(0));
        p.level = 1;
        while (p.level < 1000 && p.experience >= experienceForLevel(p.level + 1)) {
            ++p.level;
        }
        p.maxHealth = maxHealthForLevel(p.level);
        p.health = std::clamp(j.value("health", p.maxHealth), 1, p.maxHealth);
    } catch (...) {
        return false;
    }
    return true;
}

void Game::savePlayer(const Player& p) {
    if (!p.map) {
        return;
    }
    json storage = json::object();
    for (auto& [k, v] : p.storage) {
        storage[k] = v;
    }
    json j = {
        {"map", p.map->id},           {"x", p.pos.x},      {"y", p.pos.y}, {"z", p.pos.z}, {"dir", int(p.info.dir)}, {"storage", storage},
        {"experience", p.experience}, {"health", p.health}};
    const auto path = config_.resolve(config_.playersDir) / (p.name() + ".json");
    std::ofstream out(path);
    if (out) {
        out << j.dump(1);
    } else {
        log::warn("Could not save player {}", p.name());
    }
}

Player* Game::enterWorld(std::shared_ptr<ClientSink> sink, const Account& account, std::string& error) {
    if (players().size() >= size_t(config_.maxPlayers)) {
        error = "Server is full.";
        return nullptr;
    }
    if (getPlayerByName(account.characterName)) {
        error = "Character is already online.";
        return nullptr;
    }
    auto p = createPlayer(std::move(sink), account);
    Map* map = nullptr;
    const auto pos = findEnterPosition(*p, map);
    if (!pos) {
        error = "No free spawn position.";
        return nullptr;
    }
    Player* raw = p.get();
    creatures_[raw->id()] = std::move(p);
    raw->map = map;
    raw->pos = *pos;
    map->getOrCreateTile(raw->pos).addCreature(raw->id());
    map->indexCreature(raw->id(), raw->pos);
    announceEnterWorld(*raw);
    scripts_->onPlayerLogin(*raw);
    if (getPlayer(raw->id())) {
        scripts_->onPlayerEnterMap(*raw, map->id);
    }
    return getPlayer(raw->id());
}

std::unique_ptr<Player> Game::createPlayer(std::shared_ptr<ClientSink> sink, const Account& account) {
    auto p = std::make_unique<Player>();
    p->info.id = nextPlayerId_++;
    p->info.name = account.characterName;
    p->info.type = CreatureType::Player;
    p->info.outfit = account.outfit;
    p->info.stepMs = static_cast<uint16_t>(config_.playerStepMs);
    p->sink = std::move(sink);
    p->accountLogin = account.login;
    return p;
}

// Saved position if valid and free (or a free tile near it), else near the start map spawn.
std::optional<Position> Game::findEnterPosition(Player& p, Map*& map) {
    std::string mapId;
    map = loadPlayer(p, mapId) ? getMap(mapId) : nullptr;
    p.info.health = p.healthPercent();
    if (!map || !map->inBounds(p.pos)) {
        map = getMap(config_.startMap);
        p.pos = map->spawn;
    }
    if (auto free = findFreePosition(*map, p.pos, 3)) {
        return free;
    }
    map = getMap(config_.startMap);
    return findFreePosition(*map, map->spawn, 6);
}

// EnterWorldResponse (sent by the game before the map), map, stats, and the spectators' view.
void Game::announceEnterWorld(Player& p) {
    Map& map = *p.map;
    auto w = message(ServerOp::EnterWorldResponse);
    w.addByte(1);
    w.addString("");
    w.add<uint32_t>(p.id());
    w.addString(map.id);
    w.addString(map.name);
    p.send(std::move(w));
    sendFullMap(p, ServerOp::MapDescription);
    sendPlayerStats(p);
    for (Player* s : spectators(map, p.pos)) {
        if (s != &p) {
            sendCreatureAdd(*s, p);
        }
    }
    sendEffect(map, p.pos, Effect::Teleport);
    log::info("Player {} entered world at {}:{}", p.name(), map.id, p.pos.str());
    sendTextMessage(p, "Welcome to " + map.name + ", " + p.name() + "!", MessageType::Event);
}

void Game::leaveWorld(uint32_t playerId) {
    Player* p = getPlayer(playerId);
    if (!p) {
        return;
    }
    scripts_->onPlayerLogout(*p);
    p = getPlayer(playerId);
    if (!p) {
        return;
    }
    savePlayer(*p);
    clearTargetsOn(playerId);
    Map& map = *p->map;
    for (Player* s : spectators(map, p->pos)) {
        if (s != p) {
            sendCreatureRemove(*s, *p);
        }
    }
    sendEffect(map, p->pos, Effect::Puff);
    if (Tile* t = map.getTile(p->pos)) {
        t->removeCreature(p->id());
    }
    map.unindexCreature(p->id(), p->pos);
    log::info("Player {} left the world", p->name());
    p->sink.reset();
    creatures_.erase(playerId);
}

// ---------------------------------------------------------------- lookups

Creature* Game::getCreature(uint32_t id) {
    auto it = creatures_.find(id);
    return it == creatures_.end() ? nullptr : it->second.get();
}

Player* Game::getPlayer(uint32_t id) {
    Creature* c = getCreature(id);
    return c && c->isPlayer() ? static_cast<Player*>(c) : nullptr;
}

Player* Game::getPlayerByName(const std::string& name) {
    for (auto& [id, c] : creatures_) {
        if (c->isPlayer() && c->name() == name) {
            return static_cast<Player*>(c.get());
        }
    }
    return nullptr;
}

std::vector<Player*> Game::players() {
    std::vector<Player*> v;
    for (auto& [id, c] : creatures_) {
        if (c->isPlayer()) {
            v.push_back(static_cast<Player*>(c.get()));
        }
    }
    std::sort(v.begin(), v.end(), [](Player* a, Player* b) { return a->id() < b->id(); });
    return v;
}

std::vector<uint32_t> Game::npcIds() const {
    std::vector<uint32_t> v;
    for (auto& [id, c] : creatures_) {
        if (c->isNpc()) {
            v.push_back(id);
        }
    }
    std::sort(v.begin(), v.end());
    return v;
}

std::vector<uint32_t> Game::monsterIds() const {
    std::vector<uint32_t> v;
    for (auto& [id, c] : creatures_) {
        if (c->isMonster()) {
            v.push_back(id);
        }
    }
    std::sort(v.begin(), v.end());
    return v;
}

Map* Game::getMap(const std::string& id) {
    auto it = maps_.find(id);
    return it == maps_.end() ? nullptr : it->second.get();
}

std::function<const CreatureInfo*(uint32_t)> Game::creatureLookup() {
    return [this](uint32_t id) -> const CreatureInfo* {
        Creature* c = getCreature(id);
        return c ? &c->info : nullptr;
    };
}

std::vector<Player*> Game::spectators(const Map& map, const Position& pos) {
    // A viewer up to 7 floors away (surface) sees with an offset of up to 7 tiles.
    constexpr int M = 8;
    std::vector<Player*> out;
    map.forEachCreatureIn(int(pos.x) - VIEW_RIGHT - M, int(pos.y) - VIEW_BOTTOM - M, int(pos.x) + VIEW_LEFT + M, int(pos.y) + VIEW_TOP + M,
                          0, MAX_Z, [&](uint32_t id) {
                              Player* p = getPlayer(id);
                              if (p && p->map == &map && canSee(p->pos, pos)) {
                                  out.push_back(p);
                              }
                          });
    std::sort(out.begin(), out.end(), [](Player* a, Player* b) { return a->id() < b->id(); });
    return out;
}

std::optional<Position> Game::findFreePosition(const Map& map, const Position& around, int radius) {
    for (int r = 0; r <= radius; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) {
                    continue;
                }
                const int x = around.x + dx, y = around.y + dy;
                if (x < 0 || y < 0) {
                    continue;
                }
                Position p{uint16_t(x), uint16_t(y), around.z};
                if (!map.inBounds(p)) {
                    continue;
                }
                const Tile* t = map.getTile(p);
                if (t && t->isFree(items_)) {
                    return p;
                }
            }
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- outgoing helpers

void Game::sendCreatureAdd(Player& to, const Creature& c) {
    auto w = message(ServerOp::CreatureAdd);
    w.addPosition(c.pos);
    writeCreature(w, c.info);
    to.send(std::move(w));
}

void Game::sendCreatureRemove(Player& to, const Creature& c) {
    auto w = message(ServerOp::CreatureRemove);
    w.add<uint32_t>(c.id());
    to.send(std::move(w));
}

void Game::sendFullMap(Player& p, ServerOp op) {
    auto w = message(op);
    w.addPosition(p.pos);
    encodeArea(w, *p.map, int(p.pos.x) - VIEW_LEFT, int(p.pos.y) - VIEW_TOP, p.pos.z, VIEW_W, VIEW_H, creatureLookup());
    p.send(std::move(w));
}

void Game::sendMapSlice(Player& p, Direction dir) {
    int x0 = int(p.pos.x) - VIEW_LEFT, y0 = int(p.pos.y) - VIEW_TOP, w_ = VIEW_W, h = VIEW_H;
    switch (dir) {
        case Direction::North:
            h = 1;
            break;
        case Direction::South:
            y0 = int(p.pos.y) + VIEW_BOTTOM;
            h = 1;
            break;
        case Direction::East:
            x0 = int(p.pos.x) + VIEW_RIGHT;
            w_ = 1;
            break;
        case Direction::West:
            w_ = 1;
            break;
    }
    auto w = message(ServerOp::MapSlice);
    w.addPosition(p.pos);
    w.add<uint32_t>(static_cast<uint32_t>(x0));
    w.add<uint32_t>(static_cast<uint32_t>(y0));
    w.addByte(static_cast<uint8_t>(w_));
    w.addByte(static_cast<uint8_t>(h));
    encodeArea(w, *p.map, x0, y0, p.pos.z, w_, h, creatureLookup());
    p.send(std::move(w));
}

void Game::sendTileUpdate(Map& map, const Position& pos) {
    const Tile* t = map.getTile(pos);
    for (Player* s : spectators(map, pos)) {
        auto w = message(ServerOp::TileUpdate);
        w.addPosition(pos);
        if (t) {
            writeTileContent(w, *t, creatureLookup());
        } else {
            Tile empty(pos);
            writeTileContent(w, empty, nullptr);
        }
        s->send(std::move(w));
    }
}

void Game::sendEffect(Map& map, const Position& pos, Effect effect) {
    for (Player* s : spectators(map, pos)) {
        auto w = message(ServerOp::MagicEffect);
        w.addPosition(pos);
        w.addByte(static_cast<uint8_t>(effect));
        s->send(std::move(w));
    }
}

void Game::sendTextMessage(Player& p, const std::string& text, MessageType type) {
    auto w = message(ServerOp::TextMessage);
    w.addByte(static_cast<uint8_t>(type));
    w.addString(text.substr(0, 1024));
    p.send(std::move(w));
}

void Game::broadcast(const std::string& text) {
    for (Player* p : players()) {
        sendTextMessage(*p, text, MessageType::Event);
    }
}

// ---------------------------------------------------------------- movement

void Game::moveCreature(Creature& c, Map& newMap, const Position& newPos, MoveKind kind) {
    Map& oldMap = *c.map;
    const Position oldPos = c.pos;
    if (kind == MoveKind::Teleport) {
        const std::vector<Player*> oldSpecs = spectators(oldMap, oldPos);
        relocate(c, newMap, newPos);
        announceTeleport(c, oldMap, oldPos, oldSpecs);
    } else {
        relocate(c, newMap, newPos);
        announceStep(c, oldPos, kind);
    }
}

void Game::relocate(Creature& c, Map& newMap, const Position& newPos) {
    if (Tile* t = c.map->getTile(c.pos)) {
        t->removeCreature(c.id());
    }
    c.map->unindexCreature(c.id(), c.pos);
    c.map = &newMap;
    c.pos = newPos;
    newMap.getOrCreateTile(newPos).addCreature(c.id());
    newMap.indexCreature(c.id(), newPos);
}

void Game::sendCreatureMove(Player& to, const Creature& c, const Position& from) {
    auto w = message(ServerOp::CreatureMove);
    w.add<uint32_t>(c.id());
    w.addPosition(from);
    w.addPosition(c.pos);
    w.addByte(uint8_t(c.info.dir));
    w.add<uint16_t>(c.info.stepMs);
    to.send(std::move(w));
}

// Players that see either end of a step (each once).
std::vector<Player*> Game::stepSpectators(Map& map, const Position& from, const Position& to) {
    std::vector<Player*> all = spectators(map, from);
    for (Player* p : spectators(map, to)) {
        if (std::find(all.begin(), all.end(), p) == all.end()) {
            all.push_back(p);
        }
    }
    return all;
}

// Walk or floor step: animated move for those who see both ends, add/remove for the others.
void Game::announceStep(Creature& c, const Position& oldPos, MoveKind kind) {
    for (Player* s : stepSpectators(*c.map, oldPos, c.pos)) {
        if (s == &c) {
            announceOwnStep(*s, oldPos, kind);
            continue;
        }
        const bool seeOld = canSee(s->pos, oldPos), seeNew = canSee(s->pos, c.pos);
        if (seeOld && seeNew) {
            sendCreatureMove(*s, c, oldPos);
        } else if (seeOld) {
            sendCreatureRemove(*s, c);
        } else if (seeNew) {
            sendCreatureAdd(*s, c);
        }
    }
}

// The moving player gets the move plus the new map part (a whole floor after a floor step).
void Game::announceOwnStep(Player& p, const Position& oldPos, MoveKind kind) {
    sendCreatureMove(p, p, oldPos);
    if (kind == MoveKind::FloorStep) {
        p.pendingWalk.reset();
        sendFullMap(p, ServerOp::FloorChange);
    } else {
        sendMapSlice(p, p.info.dir);
    }
}

void Game::announceTeleport(Creature& c, Map& oldMap, const Position& oldPos, const std::vector<Player*>& oldSpecs) {
    for (Player* s : oldSpecs) {
        if (s != &c) {
            sendCreatureRemove(*s, c);
        }
    }
    sendEffect(oldMap, oldPos, Effect::Puff);
    if (c.isPlayer()) {
        sendTeleportedMap(static_cast<Player&>(c), oldMap, oldPos);
    }
    for (Player* s : spectators(*c.map, c.pos)) {
        if (s != &c) {
            sendCreatureAdd(*s, c);
        }
    }
    sendEffect(*c.map, c.pos, Effect::Teleport);
}

void Game::sendTeleportedMap(Player& p, const Map& oldMap, const Position& oldPos) {
    p.pendingWalk.reset();
    if (&oldMap != p.map) {
        auto w = message(ServerOp::MapChange);
        w.addString(p.map->id);
        w.addString(p.map->name);
        p.send(std::move(w));
        sendFullMap(p, ServerOp::MapDescription);
    } else {
        sendFullMap(p, oldPos.z != p.pos.z ? ServerOp::FloorChange : ServerOp::MapDescription);
    }
}

bool Game::walkCreature(Creature& c, Direction dir) {
    if (!c.map) {
        return false;
    }
    const Position dest = c.pos.moved(dir);
    const Tile* t = dest != c.pos && c.map->inBounds(dest) ? c.map->getTile(dest) : nullptr;
    bool ok = t && t->isFree(items_);
    if (ok && c.isNpc()) {
        // NPCs never use transitions and stay inside their wander area
        auto& n = static_cast<Npc&>(c);
        if (t->transitionItem() || std::abs(int(dest.x) - int(n.home.x)) > n.wanderRadius ||
            std::abs(int(dest.y) - int(n.home.y)) > n.wanderRadius) {
            ok = false;
        }
    }
    if (ok && c.isMonster() && (t->transitionItem() || isProtectionZone(*c.map, dest))) {
        ok = false;
    }
    if (!ok || c.pendingFloorStep) {
        return false;
    }
    const Position from = c.pos;
    c.info.dir = dir;
    moveCreature(c, *c.map, dest, MoveKind::Step);
    c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
    afterStep(c, from);
    return true;
}

void Game::afterStep(Creature& c, const Position& from) {
    const uint32_t id = c.id();
    Map* map = c.map;
    const Position pos = c.pos;
    if (c.isPlayer()) {
        scripts_->onPlayerMove(static_cast<Player&>(c), from, pos);
    }
    Creature* cc = getCreature(id);
    if (!cc || cc->map != map || cc->pos != pos) {
        return;  // a script moved or removed it
    }
    const Tile* tile = map->getTile(pos);
    if (!tile) {
        return;
    }
    if (const Item* a = tile->actionItem()) {
        scripts_->onStepIn(*cc, a->actionId, pos);
        cc = getCreature(id);
        if (!cc || cc->map != map || cc->pos != pos) {
            return;
        }
        tile = map->getTile(pos);
    }
    if (const Item* ti = tile ? tile->transitionItem() : nullptr; ti && cc->isPlayer() && transitionTriggersOnStep(ti->transition->type)) {
        const Transition tr = *ti->transition;
        performTransition(static_cast<Player&>(*cc), tr, from, true);
    }
}

// Stairs, holes and ladders inside one map move the creature like a normal step (walk animation,
// no teleport effects); the client interpolates across floors using the perspective offset.
static bool isFloorStepTransition(const Transition& t, const Map& current) {
    return (t.type == TransitionType::Stairs || t.type == TransitionType::FloorChange || t.type == TransitionType::Ladder) &&
           (t.destMap.empty() || t.destMap == current.id);
}

bool Game::floorStep(Creature& c, const Position& dest) {
    if (!c.map || !c.map->inBounds(dest)) {
        return false;
    }
    auto free = findFreePosition(*c.map, dest, 1);
    if (!free) {
        return false;
    }
    // perspective-adjusted distance: a floor up shifts the view by one tile; long jumps fall back to teleports
    const Position from = c.pos;
    const int dz = int(free->z) - int(c.pos.z);
    const int ax = int(free->x) - int(c.pos.x) + dz, ay = int(free->y) - int(c.pos.y) + dz;
    if (std::max(std::abs(ax), std::abs(ay)) > 2) {
        moveCreature(c, *c.map, *free, MoveKind::Teleport);
    } else {
        moveCreature(c, *c.map, *free, MoveKind::FloorStep);
    }
    c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
    if (c.isPlayer()) {
        scripts_->onPlayerMove(static_cast<Player&>(c), from, c.pos);
    }
    return true;
}

bool Game::performTransition(Player& p, const Transition& t, const Position& from, bool deferred) {
    const uint32_t id = p.id();
    if (!scripts_->onTransition(p, t, from)) {
        return false;
    }
    Player* pp = getPlayer(id);
    if (!pp) {
        return false;
    }
    if (isFloorStepTransition(t, *pp->map)) {
        if (deferred) {
            pp->pendingFloorStep = std::make_pair(pp->pos, t.dest);
            return true;
        }
        if (!floorStep(*pp, t.dest)) {
            sendTextMessage(*pp, "The passage is blocked.", MessageType::Warning);
            return false;
        }
        return true;
    }
    const std::string mapId = t.destMap.empty() ? pp->map->id : t.destMap;
    const bool mapChanged = mapId != pp->map->id;
    if (!teleportCreature(*pp, mapId, t.dest)) {
        sendTextMessage(*pp, "The passage is blocked.", MessageType::Warning);
        return false;
    }
    if (mapChanged && (pp = getPlayer(id))) {
        scripts_->onPlayerEnterMap(*pp, mapId);
    }
    return true;
}

bool Game::teleportCreature(Creature& c, const std::string& mapId, const Position& dest, bool effect) {
    Map* m = getMap(mapId);
    if (!m || !m->inBounds(dest)) {
        return false;
    }
    auto free = findFreePosition(*m, dest, 2);
    if (!free) {
        return false;
    }
    (void)effect;
    c.pendingFloorStep.reset();
    moveCreature(c, *m, *free, MoveKind::Teleport);
    c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
    return true;
}

void Game::turnCreature(Creature& c, Direction dir) {
    if (c.info.dir == dir) {
        return;
    }
    c.info.dir = dir;
    for (Player* s : spectators(*c.map, c.pos)) {
        auto w = message(ServerOp::CreatureTurn);
        w.add<uint32_t>(c.id());
        w.addByte(uint8_t(dir));
        s->send(std::move(w));
    }
}

void Game::creatureSay(Creature& c, const std::string& text) {
    for (Player* s : spectators(*c.map, c.pos)) {
        auto w = message(ServerOp::CreatureSay);
        w.add<uint32_t>(c.id());
        w.addString(c.name());
        w.addPosition(c.pos);
        w.addString(text);
        s->send(std::move(w));
    }
}

// ---------------------------------------------------------------- player requests

void Game::playerWalk(uint32_t playerId, Direction dir) {
    Player* p = getPlayer(playerId);
    if (!p) {
        return;
    }
    if (now() < p->nextStepAt || p->pendingFloorStep) {
        p->pendingWalk = dir;  // queue a single step (TFS-like walk queue of depth 1)
        return;
    }
    if (!walkCreature(*p, dir)) {
        if ((p = getPlayer(playerId))) {
            turnCreature(*p, dir);
            auto w = message(ServerOp::CancelWalk);
            w.addByte(uint8_t(p->info.dir));
            p->send(std::move(w));
        }
    }
}

void Game::playerTurn(uint32_t playerId, Direction dir) {
    if (Player* p = getPlayer(playerId)) {
        turnCreature(*p, dir);
    }
}

void Game::playerUse(uint32_t playerId, const Position& pos) {
    Player* p = getPlayer(playerId);
    if (!p) {
        return;
    }
    if (!pos.isAdjacent(p->pos)) {
        sendTextMessage(*p, "You are too far away.", MessageType::Warning);
        return;
    }
    const Tile* t = p->map->getTile(pos);
    if (!t || t->items().empty()) {
        return;
    }
    if (pos != p->pos) {
        turnCreature(*p, directionTo(p->pos, pos));
    }
    if (const Item* ti = t->transitionItem(); ti && ti->transition->type == TransitionType::Ladder) {
        const Transition tr = *ti->transition;
        performTransition(*p, tr, p->pos, false);
        return;
    }
    if (const Item* ai = t->actionItem()) {
        if (scripts_->onUse(*p, ai->actionId, pos, ai->typeId)) {
            return;
        }
    }
    if ((p = getPlayer(playerId))) {
        const Item& top = t->items().back();
        const ItemType* type = items_.get(top.typeId);
        std::string text = "You see " + (type ? type->name : std::string("something")) + ".";
        if (type && !type->description.empty()) {
            text += " " + type->description;
        }
        sendTextMessage(*p, text, MessageType::Look);
    }
}

void Game::playerSay(uint32_t playerId, const std::string& raw) {
    Player* p = getPlayer(playerId);
    if (!p) {
        return;
    }
    std::string text;
    for (unsigned char ch : raw.substr(0, 255)) {
        if (ch >= 32) {
            text.push_back(char(ch));
        }
    }
    if (text.empty()) {
        return;
    }
    if (scripts_->onPlayerSay(*p, text)) {
        return;
    }
    if (!(p = getPlayer(playerId))) {
        return;
    }
    creatureSay(*p, text);
    for (uint32_t id : npcIds()) {
        auto* n = static_cast<Npc*>(getCreature(id));
        p = getPlayer(playerId);
        if (!n || !p || n->map != p->map || n->pos.z != p->pos.z) {
            continue;
        }
        if (std::max(std::abs(int(n->pos.x) - int(p->pos.x)), std::abs(int(n->pos.y) - int(p->pos.y))) <= 3) {
            scripts_->onNpcHear(*n, *p, text);
        }
    }
}

// ---------------------------------------------------------------- npcs / items

Npc* Game::createNpc(const std::string& name, uint16_t outfit, const std::string& mapId, const Position& pos) {
    Map* m = getMap(mapId);
    if (!m) {
        return nullptr;
    }
    auto free = findFreePosition(*m, pos, 2);
    if (!free) {
        return nullptr;
    }
    auto n = std::make_unique<Npc>();
    n->info.id = nextNpcId_++;
    n->info.name = name.substr(0, 32);
    n->info.type = CreatureType::Npc;
    n->info.outfit = outfit;
    n->info.stepMs = 500;
    n->map = m;
    n->pos = *free;
    n->home = *free;
    Npc* raw = n.get();
    creatures_[raw->id()] = std::move(n);
    m->getOrCreateTile(raw->pos).addCreature(raw->id());
    m->indexCreature(raw->id(), raw->pos);
    for (Player* s : spectators(*m, raw->pos)) {
        sendCreatureAdd(*s, *raw);
    }
    return raw;
}

void Game::removeNpc(uint32_t id) {
    Creature* c = getCreature(id);
    if (c && c->isNpc()) {
        removeCreature(id);
    }
}

void Game::removeCreature(uint32_t id) {
    Creature* c = getCreature(id);
    if (!c || c->isPlayer()) {
        return;
    }
    for (Player* s : spectators(*c->map, c->pos)) {
        sendCreatureRemove(*s, *c);
    }
    if (Tile* t = c->map->getTile(c->pos)) {
        t->removeCreature(id);
    }
    c->map->unindexCreature(id, c->pos);
    if (c->isNpc()) {
        scripts_->onNpcRemoved(id);
    }
    clearTargetsOn(id);
    creatures_.erase(id);
}

bool Game::addItem(const std::string& mapId, const Position& pos, const Item& item) {
    Map* m = getMap(mapId);
    if (!m || !m->inBounds(pos) || !items_.get(item.typeId)) {
        return false;
    }
    Tile& t = m->getOrCreateTile(pos);
    if (t.items().size() >= MAX_ITEMS_PER_TILE) {
        return false;
    }
    t.addItem(item, items_);
    sendTileUpdate(*m, pos);
    return true;
}

bool Game::removeItem(const std::string& mapId, const Position& pos, uint16_t typeId) {
    Map* m = getMap(mapId);
    Tile* t = m ? m->getTile(pos) : nullptr;
    if (!t) {
        return false;
    }
    for (size_t i = t->items().size(); i-- > 0;) {
        if (t->items()[i].typeId == typeId) {
            t->removeItem(i);
            sendTileUpdate(*m, pos);
            return true;
        }
    }
    return false;
}

bool Game::reloadScripts() {
    for (uint32_t id : npcIds()) {
        removeNpc(id);
    }
    const bool ok = scripts_->reload();
    scripts_->onStartup();
    return ok;
}

}  // namespace g2d
