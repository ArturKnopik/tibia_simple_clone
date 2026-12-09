#include "Game.h"

#include "Core/Log.h"
#include "Map/Viewport.h"
#include "ScriptEngine.h"
#include "Serialization/MapIO.h"

#include <algorithm>

namespace g2d {

namespace asio = boost::asio;

Map g_map;

constexpr auto TICK = std::chrono::milliseconds(50);
constexpr auto NPC_THINK_INTERVAL = std::chrono::milliseconds(1000);
constexpr auto CREATURE_EVENT_THINK_INTERVAL = std::chrono::milliseconds(1000);

Game::Game(asio::io_context& io, ServerConfig config) :
    m_ioContext(io), m_tickTimer(io), m_config(std::move(config)), m_scripts(std::make_unique<ScriptEngine>(*this))
{}

Game::~Game()
{
	m_scripts.reset(); // Lua handlers first: they may refer to the creatures
	m_creatures.clear();
	g_map.clear();
}

bool Game::init(std::string& error)
{
	if (!m_items.load(m_config.resolve(m_config.itemsFile), error) ||
	    !m_assets.load(m_config.resolve(m_config.assetsFile), error)) {
		return false;
	}
	log::info("Loaded {} item types (hash {:08x}), {} outfits, {} effects, {} missiles", m_items.all().size(),
	          m_items.hash(), m_assets.outfits().size(), m_assets.effects().size(), m_assets.missiles().size());
	resolveEffects();
	if (!loadWorldMap(error)) {
		return false;
	}
	std::error_code ec;
	std::filesystem::create_directories(m_config.resolve(m_config.playersDir), ec);
	m_scripts->load(m_config.resolve(m_config.luaDir));
	log::info("Scripts registered {} monster types and {} spawns", m_monsterTypes.size(), m_spawns.size());
	return true;
}

bool Game::loadWorldMap(std::string& error)
{
	m_creatures.clear();
	if (!loadMap(m_config.resolve(m_config.map), g_map, m_items, error)) {
		return false;
	}
	g_map.loadAllChunks(); // validated below; idle chunks are unloaded by the first chunk pass
	log::info("Loaded world map '{}' ({} chunks, {} tiles, {} permanent chunks) from {}", g_map.name,
	          g_map.loadedChunkCount(), g_map.tileCount(), g_map.permanentChunks().size(), m_config.map);
	// validate transitions so broken map data is reported at startup
	g_map.forEachTile([&](const Tile& t) {
		for (auto& it : t.items()) {
			if (!it.transition) {
				continue;
			}
			const Tile* dt = g_map.getTile(it.transition->dest);
			if (!dt || !dt->isWalkable(m_items)) {
				log::warn("Map {}: transition target {} is not walkable", t.position().str(),
				          it.transition->dest.str());
			}
		}
	});
	return true;
}

void Game::resolveEffects()
{
	const auto resolve = [&](const std::string& name) -> std::optional<EffectId> {
		if (name.empty()) {
			return std::nullopt;
		}
		const auto id = m_assets.effectId(name);
		if (!id) {
			log::warn("config effects: unknown effect '{}'", name);
			return std::nullopt;
		}
		return EffectId(*id);
	};
	const EngineEffects& names = m_config.effects;
	m_effects = {resolve(names.login), resolve(names.logout), resolve(names.teleportFrom), resolve(names.teleportTo),
	             resolve(names.hit),   resolve(names.block),  resolve(names.death),        resolve(names.levelUp)};
}

void Game::start()
{
	m_running = true;
	m_scripts->onStartup();
	updateSpawns(now());
	scheduleTick();
}

void Game::shutdown()
{
	if (m_running) {
		m_scripts->onShutdown();
	}
	m_running = false;
	m_tickTimer.cancel();
	m_scheduler.clear();
	for (Player* p : players()) {
		savePlayer(*p);
		if (p->sink) {
			p->sink->kick("Server shutting down");
		}
	}
}

void Game::scheduleTick()
{
	if (!m_running) {
		return;
	}
	m_tickTimer.expires_after(TICK);
	m_tickTimer.async_wait([this](boost::system::error_code ec) {
		if (ec || !m_running) {
			return;
		}
		tick();
		scheduleTick();
	});
}

void Game::tick()
{
	const auto t = now();
	processFloorSteps(t);
	processPendingWalks(t);
	for (Player* p : players()) {
		playerCombat(*p, t);
	}
	thinkMonsters(t);
	if (t >= m_nextSpawnCheck) {
		m_nextSpawnCheck = t + std::chrono::seconds(1);
		updateSpawns(t);
		updateChunks(t);
	}
	thinkNpcs(t);
	thinkCreatureEvents(t);
	m_scripts->onGlobalThink(t);
	m_scheduler.runDue(t);
}

// Floor steps (stairs, holes) start once the walk onto the stairs tile has been animated.
void Game::processFloorSteps(TimePoint t)
{
	std::vector<uint32_t> ids;
	for (auto& [id, c] : m_creatures) {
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
			continue; // moved by a script meanwhile
		}
		if (!floorStep(*c, dest) && c->isPlayer()) {
			sendTextMessage(static_cast<Player&>(*c), "The passage is blocked.", MessageType::Warning);
		}
	}
}

// Keeps the chunks around every player alive and frees the rest after the configured idle time.
void Game::updateChunks(TimePoint t)
{
	for (Player* player : players()) {
		// the client view plus the perspective offset of other floors and one chunk of look-ahead
		constexpr int KEEP_MARGIN = MAX_Z + Map::CHUNK_SIZE;
		g_map.markChunksActive(
		    int(player->pos.x) - VIEW_LEFT - KEEP_MARGIN, int(player->pos.y) - VIEW_TOP - KEEP_MARGIN,
		    int(player->pos.x) + VIEW_RIGHT + KEEP_MARGIN, int(player->pos.y) + VIEW_BOTTOM + KEEP_MARGIN, t);
	}
	if (const size_t unloaded = g_map.unloadIdleChunks(t, std::chrono::seconds(m_config.chunkUnloadDelaySec))) {
		log::debug("Unloaded {} idle chunks ({} still loaded)", unloaded, g_map.loadedChunkCount());
	}
}

// A walk key pressed during the previous step is executed as soon as the step ends.
void Game::processPendingWalks(TimePoint t)
{
	for (Player* p : players()) {
		if (p->pendingWalk && t >= p->nextStepAt && !p->pendingFloorStep) {
			const Direction d = *p->pendingWalk;
			p->pendingWalk.reset();
			playerWalk(p->id(), d);
		}
	}
}

// AI (targeting, path finding, Lua think) runs only for creatures some player can see: units nobody watches
// keep their state until a player comes close again.
bool Game::isSeenByAnyPlayer(const Creature& c) { return !spectators(c.pos).empty(); }

void Game::thinkMonsters(TimePoint t)
{
	for (uint32_t id : monsterIds()) {
		Creature* c = getCreature(id);
		if (c && c->isMonster() && isSeenByAnyPlayer(*c)) {
			monsterThink(static_cast<Monster&>(*c), t);
		}
	}
}

void Game::thinkNpcs(TimePoint t)
{
	for (uint32_t id : npcIds()) {
		Creature* c = getCreature(id);
		if (!c || !c->isNpc()) {
			continue;
		}
		auto* n = static_cast<Npc*>(c);
		if (t >= n->nextThinkAt && isSeenByAnyPlayer(*n)) {
			n->nextThinkAt = t + NPC_THINK_INTERVAL;
			m_scripts->onNpcThink(*n);
		}
	}
}

// "think" creature events of creatures that registered any event, once per second.
void Game::thinkCreatureEvents(TimePoint t)
{
	std::vector<uint32_t> ids;
	for (auto& [id, c] : m_creatures) {
		if (!c->events.empty() && t >= c->nextEventThinkAt) {
			ids.push_back(id);
		}
	}
	std::sort(ids.begin(), ids.end());
	for (uint32_t id : ids) {
		if (Creature* c = getCreature(id)) {
			c->nextEventThinkAt = t + CREATURE_EVENT_THINK_INTERVAL;
			m_scripts->onThink(*c, int(CREATURE_EVENT_THINK_INTERVAL.count()));
		}
	}
}

// ---------------------------------------------------------------- accounts / login

bool Game::claimAccount(const std::string& login) { return m_onlineAccounts.insert(login).second; }
void Game::releaseAccount(const std::string& login) { m_onlineAccounts.erase(login); }

void Game::giveStarterItems(Player& p)
{
	for (const StarterItem& starter : m_config.starterItems) {
		if (m_items.get(starter.id) && starter.count > 0) {
			p.inventory.add(Item(starter.id, starter.count), m_items);
		}
	}
}

Player* Game::enterWorld(std::shared_ptr<ClientSink> sink, const Account& account, std::string& error)
{
	if (players().size() >= size_t(m_config.maxPlayers)) {
		error = "Server is full.";
		return nullptr;
	}
	if (getPlayerByName(account.characterName)) {
		error = "Character is already online.";
		return nullptr;
	}
	auto p = createPlayer(std::move(sink), account);
	const auto pos = findEnterPosition(*p);
	if (!pos) {
		error = "No free spawn position.";
		return nullptr;
	}
	Player* raw = p.get();
	m_creatures[raw->id()] = std::move(p);
	placeCreature(*raw, *pos);
	announceEnterWorld(*raw);
	m_scripts->onLogin(*raw);
	return getPlayer(raw->id());
}

std::unique_ptr<Player> Game::createPlayer(std::shared_ptr<ClientSink> sink, const Account& account)
{
	auto p = std::make_unique<Player>();
	p->info.id = m_nextPlayerId++;
	p->info.name = account.characterName;
	p->info.type = CreatureType::Player;
	p->info.outfit = account.outfit;
	p->info.stepMs = static_cast<uint16_t>(m_config.playerStepMs);
	p->sink = std::move(sink);
	p->accountLogin = account.login;
	return p;
}

// Saved position if valid and free (or a free tile near it), else near the map spawn.
std::optional<Position> Game::findEnterPosition(Player& p)
{
	const bool loaded = loadPlayer(p);
	recalculateStats(p);
	p.health = std::clamp(p.health, 1, p.maxHealth);
	p.info.health = p.healthPercent();
	if (!loaded || !Map::isValidPosition(p.pos)) {
		p.pos = g_map.spawn;
	}
	if (auto free = findFreePosition(p.pos, 3)) {
		return free;
	}
	return findFreePosition(g_map.spawn, 6);
}

void Game::placeCreature(Creature& c, const Position& pos)
{
	c.pos = pos;
	c.placed = true;
	g_map.getOrCreateTile(pos).addCreature(c.id());
	g_map.indexCreature(c.id(), pos);
}

// EnterWorldResponse (sent by the game before the map), map, stats, and the spectators' view.
void Game::announceEnterWorld(Player& p)
{
	auto w = message(ServerOp::EnterWorldResponse);
	w.addByte(1);
	w.addString("");
	w.add<uint32_t>(p.id());
	w.addString(g_map.id);
	w.addString(g_map.name);
	p.send(std::move(w));
	sendFullMap(p, ServerOp::MapDescription);
	sendPlayerStats(p);
	sendInventory(p);
	sendEquipment(p);
	for (Player* s : spectators(p.pos)) {
		if (s != &p) {
			sendCreatureAdd(*s, p);
		}
	}
	sendEffect(p.pos, m_effects.login);
	log::info("Player {} entered world at {}", p.name(), p.pos.str());
	sendTextMessage(p, "Welcome to " + g_map.name + ", " + p.name() + "!", MessageType::Event);
}

void Game::leaveWorld(uint32_t playerId)
{
	Player* p = getPlayer(playerId);
	if (!p) {
		return;
	}
	m_scripts->onLogout(*p);
	p = getPlayer(playerId);
	if (!p) {
		return;
	}
	savePlayer(*p);
	clearTargetsOn(playerId);
	for (Player* s : spectators(p->pos)) {
		if (s != p) {
			sendCreatureRemove(*s, *p);
		}
	}
	sendEffect(p->pos, m_effects.logout);
	if (Tile* t = g_map.getTile(p->pos)) {
		t->removeCreature(p->id());
	}
	g_map.unindexCreature(p->id(), p->pos);
	log::info("Player {} left the world", p->name());
	p->sink.reset();
	m_creatures.erase(playerId);
}

// ---------------------------------------------------------------- lookups

Creature* Game::getCreature(uint32_t id)
{
	auto it = m_creatures.find(id);
	return it == m_creatures.end() ? nullptr : it->second.get();
}

Player* Game::getPlayer(uint32_t id)
{
	Creature* c = getCreature(id);
	return c && c->isPlayer() ? static_cast<Player*>(c) : nullptr;
}

Player* Game::getPlayerByName(const std::string& name)
{
	for (auto& [id, c] : m_creatures) {
		if (c->isPlayer() && c->name() == name) {
			return static_cast<Player*>(c.get());
		}
	}
	return nullptr;
}

std::vector<Player*> Game::players()
{
	std::vector<Player*> v;
	for (auto& [id, c] : m_creatures) {
		if (c->isPlayer()) {
			v.push_back(static_cast<Player*>(c.get()));
		}
	}
	std::sort(v.begin(), v.end(), [](Player* a, Player* b) { return a->id() < b->id(); });
	return v;
}

std::vector<uint32_t> Game::npcIds() const
{
	std::vector<uint32_t> v;
	for (auto& [id, c] : m_creatures) {
		if (c->isNpc()) {
			v.push_back(id);
		}
	}
	std::sort(v.begin(), v.end());
	return v;
}

std::vector<uint32_t> Game::monsterIds() const
{
	std::vector<uint32_t> v;
	for (auto& [id, c] : m_creatures) {
		if (c->isMonster()) {
			v.push_back(id);
		}
	}
	std::sort(v.begin(), v.end());
	return v;
}

std::function<const CreatureInfo*(uint32_t)> Game::creatureLookup()
{
	return [this](uint32_t id) -> const CreatureInfo* {
		Creature* c = getCreature(id);
		return c ? &c->info : nullptr;
	};
}

std::vector<Player*> Game::spectators(const Position& pos)
{
	// A viewer up to 7 floors away (surface) sees with an offset of up to 7 tiles.
	constexpr int M = 8;
	std::vector<Player*> out;
	g_map.forEachCreatureIn(int(pos.x) - VIEW_RIGHT - M, int(pos.y) - VIEW_BOTTOM - M, int(pos.x) + VIEW_LEFT + M,
	                        int(pos.y) + VIEW_TOP + M, 0, MAX_Z, [&](uint32_t id) {
		                        Player* p = getPlayer(id);
		                        if (p && canSee(p->pos, pos)) {
			                        out.push_back(p);
		                        }
	                        });
	std::sort(out.begin(), out.end(), [](Player* a, Player* b) { return a->id() < b->id(); });
	return out;
}

std::optional<Position> Game::findFreePosition(const Position& around, int radius)
{
	for (int r = 0; r <= radius; ++r) {
		for (int dy = -r; dy <= r; ++dy) {
			for (int dx = -r; dx <= r; ++dx) {
				if (std::max(std::abs(dx), std::abs(dy)) != r) {
					continue;
				}
				const int x = around.x + dx, y = around.y + dy;
				if (x < 0 || y < 0 || x > 0xFFFF || y > 0xFFFF) {
					continue;
				}
				Position p{uint16_t(x), uint16_t(y), around.z};
				if (!Map::isValidPosition(p)) {
					continue;
				}
				const Tile* t = g_map.getTile(p);
				if (t && t->isFree(m_items)) {
					return p;
				}
			}
		}
	}
	return std::nullopt;
}

// ---------------------------------------------------------------- outgoing helpers

void Game::sendCreatureAdd(Player& to, const Creature& c)
{
	auto w = message(ServerOp::CreatureAdd);
	w.addPosition(c.pos);
	writeCreature(w, c.info);
	to.send(std::move(w));
}

void Game::sendCreatureRemove(Player& to, const Creature& c)
{
	auto w = message(ServerOp::CreatureRemove);
	w.add<uint32_t>(c.id());
	to.send(std::move(w));
}

void Game::sendFullMap(Player& p, ServerOp op)
{
	auto w = message(op);
	w.addPosition(p.pos);
	encodeArea(w, g_map, int(p.pos.x) - VIEW_LEFT, int(p.pos.y) - VIEW_TOP, p.pos.z, VIEW_W, VIEW_H, creatureLookup());
	p.send(std::move(w));
}

void Game::sendMapSlice(Player& p, Direction dir)
{
	int x0 = int(p.pos.x) - VIEW_LEFT, y0 = int(p.pos.y) - VIEW_TOP, areaW = VIEW_W, h = VIEW_H;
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
			areaW = 1;
			break;
		case Direction::West:
			areaW = 1;
			break;
	}
	auto w = message(ServerOp::MapSlice);
	w.addPosition(p.pos);
	w.add<uint32_t>(static_cast<uint32_t>(x0));
	w.add<uint32_t>(static_cast<uint32_t>(y0));
	w.addByte(static_cast<uint8_t>(areaW));
	w.addByte(static_cast<uint8_t>(h));
	encodeArea(w, g_map, x0, y0, p.pos.z, areaW, h, creatureLookup());
	p.send(std::move(w));
}

void Game::sendTileUpdate(const Position& pos)
{
	const Tile* t = g_map.getTile(pos);
	for (Player* s : spectators(pos)) {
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

void Game::sendEffect(const Position& pos, std::optional<EffectId> effect)
{
	if (!effect) {
		return;
	}
	for (Player* s : spectators(pos)) {
		auto w = message(ServerOp::MagicEffect);
		w.addPosition(pos);
		w.addByte(*effect);
		s->send(std::move(w));
	}
}

void Game::sendDistanceEffect(const Position& from, const Position& to, MissileId missile)
{
	std::vector<Player*> viewers = stepSpectators(from, to);
	for (Player* viewer : viewers) {
		auto w = message(ServerOp::DistanceEffect);
		w.addPosition(from);
		w.addPosition(to);
		w.addByte(missile);
		viewer->send(std::move(w));
	}
}

void Game::sendTextMessage(Player& p, const std::string& text, MessageType type)
{
	auto w = message(ServerOp::TextMessage);
	w.addByte(static_cast<uint8_t>(type));
	w.addString(text.substr(0, 1024));
	p.send(std::move(w));
}

void Game::broadcast(const std::string& text)
{
	for (Player* p : players()) {
		sendTextMessage(*p, text, MessageType::Event);
	}
}

// ---------------------------------------------------------------- movement

void Game::moveCreature(Creature& c, const Position& newPos, MoveKind kind)
{
	const Position oldPos = c.pos;
	if (kind == MoveKind::Teleport) {
		const std::vector<Player*> oldSpecs = spectators(oldPos);
		relocate(c, newPos);
		announceTeleport(c, oldPos, oldSpecs);
	} else {
		relocate(c, newPos);
		announceStep(c, oldPos, kind);
	}
}

void Game::relocate(Creature& c, const Position& newPos)
{
	if (Tile* t = g_map.getTile(c.pos)) {
		t->removeCreature(c.id());
	}
	g_map.unindexCreature(c.id(), c.pos);
	c.pos = newPos;
	g_map.getOrCreateTile(newPos).addCreature(c.id());
	g_map.indexCreature(c.id(), newPos);
}

void Game::sendCreatureMove(Player& to, const Creature& c, const Position& from)
{
	auto w = message(ServerOp::CreatureMove);
	w.add<uint32_t>(c.id());
	w.addPosition(from);
	w.addPosition(c.pos);
	w.addByte(uint8_t(c.info.dir));
	w.add<uint16_t>(c.info.stepMs);
	to.send(std::move(w));
}

// Players that see either end of a move (each once).
std::vector<Player*> Game::stepSpectators(const Position& from, const Position& to)
{
	std::vector<Player*> all = spectators(from);
	for (Player* p : spectators(to)) {
		if (std::find(all.begin(), all.end(), p) == all.end()) {
			all.push_back(p);
		}
	}
	return all;
}

// Walk or floor step: animated move for those who see both ends, add/remove for the others.
void Game::announceStep(Creature& c, const Position& oldPos, MoveKind kind)
{
	for (Player* s : stepSpectators(oldPos, c.pos)) {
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
void Game::announceOwnStep(Player& p, const Position& oldPos, MoveKind kind)
{
	sendCreatureMove(p, p, oldPos);
	if (kind == MoveKind::FloorStep) {
		p.pendingWalk.reset();
		sendFullMap(p, ServerOp::FloorChange);
	} else {
		sendMapSlice(p, p.info.dir);
	}
}

void Game::announceTeleport(Creature& c, const Position& oldPos, const std::vector<Player*>& oldSpecs)
{
	for (Player* s : oldSpecs) {
		if (s != &c) {
			sendCreatureRemove(*s, c);
		}
	}
	sendEffect(oldPos, m_effects.teleportFrom);
	if (c.isPlayer()) {
		sendTeleportedMap(static_cast<Player&>(c), oldPos);
	}
	for (Player* s : spectators(c.pos)) {
		if (s != &c) {
			sendCreatureAdd(*s, c);
		}
	}
	sendEffect(c.pos, m_effects.teleportTo);
}

void Game::sendTeleportedMap(Player& p, const Position& oldPos)
{
	p.pendingWalk.reset();
	sendFullMap(p, oldPos.z != p.pos.z ? ServerOp::FloorChange : ServerOp::MapDescription);
}

bool Game::walkCreature(Creature& c, Direction dir)
{
	if (!c.placed) {
		return false;
	}
	const Position dest = c.pos.moved(dir);
	const Tile* t = dest != c.pos && Map::isValidPosition(dest) ? g_map.getTile(dest) : nullptr;
	bool ok = t && t->isFree(m_items);
	if (ok && c.isNpc()) {
		// NPCs never use transitions and stay inside their wander area
		auto& n = static_cast<Npc&>(c);
		if (t->transitionItem() || std::abs(int(dest.x) - int(n.home.x)) > n.wanderRadius ||
		    std::abs(int(dest.y) - int(n.home.y)) > n.wanderRadius) {
			ok = false;
		}
	}
	if (ok && c.isMonster() && (t->transitionItem() || isProtectionZone(dest))) {
		ok = false;
	}
	if (!ok || c.pendingFloorStep) {
		return false;
	}
	const Position from = c.pos;
	c.info.dir = dir;
	moveCreature(c, dest, MoveKind::Step);
	c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
	afterStep(c, from);
	return true;
}

void Game::afterStep(Creature& c, const Position& from)
{
	const uint32_t id = c.id();
	const Position pos = c.pos;
	if (c.isPlayer()) {
		m_scripts->onMove(static_cast<Player&>(c), from, pos);
	}
	Creature* cc = getCreature(id);
	if (!cc || cc->pos != pos) {
		return; // a script moved or removed it
	}
	const Tile* tile = g_map.getTile(pos);
	if (!tile) {
		return;
	}
	// step-in scripts of the items on the tile (by action id or item id); copies: scripts may change the tile
	std::vector<Item> stepItems;
	for (const Item& item : tile->items()) {
		if (m_scripts->hasStepIn(item)) {
			stepItems.push_back(item);
		}
	}
	for (const Item& item : stepItems) {
		m_scripts->onStepIn(*cc, item, pos);
		cc = getCreature(id);
		if (!cc || cc->pos != pos) {
			return;
		}
	}
	tile = g_map.getTile(pos);
	if (const Item* ti = tile ? tile->transitionItem() : nullptr;
	    ti && cc->isPlayer() && transitionTriggersOnStep(ti->transition->type)) {
		const Transition tr = *ti->transition;
		performTransition(static_cast<Player&>(*cc), tr, from, true);
	}
}

// Stairs, holes and ladders move the creature like a normal step (walk animation, no teleport
// effects); the client interpolates across floors using the perspective offset.
static bool isFloorStepTransition(const Transition& t)
{
	return t.type == TransitionType::Stairs || t.type == TransitionType::FloorChange ||
	       t.type == TransitionType::Ladder;
}

bool Game::floorStep(Creature& c, const Position& dest)
{
	if (!c.placed || !Map::isValidPosition(dest)) {
		return false;
	}
	auto free = findFreePosition(dest, 1);
	if (!free) {
		return false;
	}
	// perspective-adjusted distance: a floor up shifts the view by one tile; long jumps fall back to teleports
	const Position from = c.pos;
	const int dz = int(free->z) - int(c.pos.z);
	const int ax = int(free->x) - int(c.pos.x) + dz, ay = int(free->y) - int(c.pos.y) + dz;
	if (std::max(std::abs(ax), std::abs(ay)) > 2) {
		moveCreature(c, *free, MoveKind::Teleport);
	} else {
		moveCreature(c, *free, MoveKind::FloorStep);
	}
	c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
	if (c.isPlayer()) {
		m_scripts->onMove(static_cast<Player&>(c), from, c.pos);
	}
	return true;
}

bool Game::performTransition(Player& p, const Transition& t, const Position& from, bool deferred)
{
	const uint32_t id = p.id();
	if (!m_scripts->callbackTransition(p, t, from)) {
		return false;
	}
	Player* pp = getPlayer(id);
	if (!pp) {
		return false;
	}
	if (isFloorStepTransition(t)) {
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
	if (!teleportCreature(*pp, t.dest)) {
		sendTextMessage(*pp, "The passage is blocked.", MessageType::Warning);
		return false;
	}
	return true;
}

bool Game::teleportCreature(Creature& c, const Position& dest)
{
	if (!c.placed || !Map::isValidPosition(dest)) {
		return false;
	}
	auto free = findFreePosition(dest, 2);
	if (!free) {
		return false;
	}
	c.pendingFloorStep.reset();
	moveCreature(c, *free, MoveKind::Teleport);
	c.nextStepAt = now() + std::chrono::milliseconds(c.info.stepMs);
	return true;
}

void Game::turnCreature(Creature& c, Direction dir)
{
	if (c.info.dir == dir) {
		return;
	}
	c.info.dir = dir;
	for (Player* s : spectators(c.pos)) {
		auto w = message(ServerOp::CreatureTurn);
		w.add<uint32_t>(c.id());
		w.addByte(uint8_t(dir));
		s->send(std::move(w));
	}
}

void Game::creatureSay(Creature& c, const std::string& text)
{
	for (Player* s : spectators(c.pos)) {
		auto w = message(ServerOp::CreatureSay);
		w.add<uint32_t>(c.id());
		w.addString(c.name());
		w.addPosition(c.pos);
		w.addString(text);
		s->send(std::move(w));
	}
}

// ---------------------------------------------------------------- player requests

void Game::playerWalk(uint32_t playerId, Direction dir)
{
	Player* p = getPlayer(playerId);
	if (!p) {
		return;
	}
	if (now() < p->nextStepAt || p->pendingFloorStep) {
		p->pendingWalk = dir; // queue a single step (walk queue of depth 1)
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

void Game::playerTurn(uint32_t playerId, Direction dir)
{
	if (Player* p = getPlayer(playerId)) {
		turnCreature(*p, dir);
	}
}

// "You see <name>. <description> (<attributes>)", passed through the onLook callbacks.
std::string Game::lookText(Player& p, const Item& item, const std::optional<Position>& pos)
{
	const ItemType* type = m_items.get(item.typeId);
	std::string text = "You see " + (item.count > 1 ? std::to_string(item.count) + " " : std::string()) +
	                   (type ? type->name : std::string("something")) + ".";
	if (type && !type->description.empty()) {
		text += " " + type->description;
	}
	if (type) {
		const ItemAttributes& a = type->attributes;
		std::string stats;
		const auto add = [&](const char* label, int value) {
			if (value != 0) {
				stats +=
				    (stats.empty() ? "" : ", ") + std::string(label) + (value > 0 ? " +" : " ") + std::to_string(value);
			}
		};
		add("attack", a.attack);
		add("defense", a.defense);
		add("armor", a.armor);
		add("health", a.maxHealth);
		add("speed", a.speed);
		if (a.slot) {
			text += " It is worn on the " + std::string(equipSlotName(*a.slot)) +
			        (stats.empty() ? "." : " (" + stats + ").");
		}
	}
	return m_scripts->callbackLook(p, item, pos, text);
}

void Game::playerUse(uint32_t playerId, const Position& pos)
{
	Player* p = getPlayer(playerId);
	if (!p) {
		return;
	}
	if (!pos.isAdjacent(p->pos)) {
		sendTextMessage(*p, "You are too far away.", MessageType::Warning);
		return;
	}
	const Tile* t = g_map.getTile(pos);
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
	// the item with an action id, else the top item
	const Item* used = t->actionItem();
	const Item item = used ? *used : t->items().back();
	if (m_scripts->onUse(*p, item, pos, ItemLocation::world(pos, item.typeId))) {
		return;
	}
	if ((p = getPlayer(playerId))) {
		sendTextMessage(*p, lookText(*p, t->items().back(), pos), MessageType::Look);
	}
}

void Game::playerSay(uint32_t playerId, const std::string& raw)
{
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
	if (m_scripts->onSay(*p, text)) {
		return;
	}
	if (!(p = getPlayer(playerId))) {
		return;
	}
	creatureSay(*p, text);
	for (uint32_t id : npcIds()) {
		auto* n = static_cast<Npc*>(getCreature(id));
		p = getPlayer(playerId);
		if (!n || !p || n->pos.z != p->pos.z) {
			continue;
		}
		if (std::max(std::abs(int(n->pos.x) - int(p->pos.x)), std::abs(int(n->pos.y) - int(p->pos.y))) <= 3) {
			m_scripts->onNpcHear(*n, *p, text);
		}
	}
}

// ---------------------------------------------------------------- npcs / creatures

Npc* Game::createNpc(const std::string& name, uint16_t outfit, const Position& pos)
{
	auto free = findFreePosition(pos, 2);
	if (!free) {
		return nullptr;
	}
	auto n = std::make_unique<Npc>();
	n->info.id = m_nextNpcId++;
	n->info.name = name.substr(0, 32);
	n->info.type = CreatureType::Npc;
	n->info.outfit = outfit;
	n->info.stepMs = 500;
	n->home = *free;
	Npc* raw = n.get();
	m_creatures[raw->id()] = std::move(n);
	placeCreature(*raw, *free);
	for (Player* s : spectators(raw->pos)) {
		sendCreatureAdd(*s, *raw);
	}
	return raw;
}

void Game::removeNpc(uint32_t id)
{
	Creature* c = getCreature(id);
	if (c && c->isNpc()) {
		removeCreature(id);
	}
}

void Game::removeCreature(uint32_t id)
{
	Creature* c = getCreature(id);
	if (!c || c->isPlayer()) {
		return;
	}
	for (Player* s : spectators(c->pos)) {
		sendCreatureRemove(*s, *c);
	}
	if (Tile* t = g_map.getTile(c->pos)) {
		t->removeCreature(id);
	}
	g_map.unindexCreature(id, c->pos);
	c->placed = false;
	if (c->isNpc()) {
		m_scripts->onNpcRemoved(id);
	}
	clearTargetsOn(id);
	m_creatures.erase(id);
}

// Scripts define NPCs, monster types, spawns and item attributes: all of them are rebuilt from the new scripts.
bool Game::reloadScripts()
{
	for (uint32_t id : npcIds()) {
		removeNpc(id);
	}
	for (uint32_t id : monsterIds()) {
		removeCreature(id);
	}
	clearScriptData();
	const bool ok = m_scripts->reload();
	for (Player* p : players()) {
		recalculateStats(*p);
		sendPlayerStats(*p);
	}
	m_scripts->onStartup();
	updateSpawns(now());
	return ok;
}

void Game::clearScriptData()
{
	m_monsterTypes.clear();
	m_spawns.clear();
	for (const ItemType* type : m_items.all()) {
		m_items.getMutable(type->id)->attributes = {};
	}
}

} // namespace g2d
