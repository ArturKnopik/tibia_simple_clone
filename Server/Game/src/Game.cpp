#include "Game.h"

#include "Core/Log.h"
#include "Map/Viewport.h"
#include "ScriptEngine.h"
#include "Map/MapIO.h"

#include <algorithm>

namespace g2d {

namespace asio = boost::asio;

Map g_map;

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
	if (!m_assets.load(m_config.resolve(m_config.assetsFile), error)) {
		return false;
	}
	log::info("Loaded assets from {} files (hash {:08x}): {} item types, {} outfits, {} effects, {} missiles, "
	          "{} animation groups",
	          m_assets.files().size(), m_assets.hash(), m_items.all().size(), m_assets.outfits().size(),
	          m_assets.effects().size(), m_assets.missiles().size(), m_assets.animationGroups().size());
	resolveEffects();
	if (!loadWorldMap(error)) {
		return false;
	}
	std::error_code errorCode;
	std::filesystem::create_directories(m_config.resolve(m_config.playersDirectory), errorCode);
	m_scripts->load(m_config.resolve(m_config.luaDirectory));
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
	g_map.forEachTile([&](const Tile& sourceTile) {
		for (auto& item : sourceTile.items()) {
			if (!item.transition) {
				continue;
			}
			const Tile* targetTile = g_map.getTile(item.transition->destination);
			if (!targetTile || !targetTile->isWalkable(m_items)) {
				log::warn("Map {}: transition target {} is not walkable", sourceTile.position().str(),
				          item.transition->destination.str());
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
	const auto startTime = now();
	updateSpawns(startTime);
	registerTickTasks(startTime);
	scheduleTick();
}

// Every timed part of the game runs through the dispatcher: world phases as recurring tasks and player
// auto-attacks / regeneration as per-player tasks. Monsters attack inside their own think cycle.
void Game::registerTickTasks(TimePoint startTime)
{
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { processFloorSteps(now()); }, startTime);
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { processPendingWalks(now()); }, startTime);
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { thinkMonsters(now()); }, startTime);
	m_dispatcher.scheduleEvery(
	    std::chrono::seconds(1),
	    [this] {
		    const auto currentTime = now();
		    updateSpawns(currentTime);
		    updateChunks(currentTime);
	    },
	    startTime);
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { thinkNpcs(now()); }, startTime);
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { thinkCreatureEvents(now()); }, startTime);
	m_dispatcher.scheduleEvery(TICK_DURATION, [this] { m_scripts->onGlobalThink(now()); }, startTime);
}

void Game::shutdown()
{
	if (m_running) {
		m_scripts->onShutdown();
	}
	m_running = false;
	m_tickTimer.cancel();
	m_decay.clear();
	m_dispatcher.clear();
	for (Player* player : players()) {
		savePlayer(*player);
		if (player->sink) {
			player->sink->kick("Server shutting down");
		}
	}
}

void Game::scheduleTick()
{
	if (!m_running) {
		return;
	}
	m_tickTimer.expires_after(TICK_DURATION);
	m_tickTimer.async_wait([this](boost::system::error_code errorCode) {
		if (errorCode || !m_running) {
			return;
		}
		tick();
		scheduleTick();
	});
}

void Game::tick()
{
	// World phases, combat timers, Lua timers and delayed work all live in the dispatcher.
	m_dispatcher.runDue(now());
}

// Floor steps (stairs, holes) start once the walk onto the stairs tile has been animated.
void Game::processFloorSteps(TimePoint now)
{
	std::vector<uint32_t> ids;
	for (auto& [id, creature] : m_creatures) {
		if (creature->pendingFloorStep) {
			ids.push_back(id);
		}
	}
	std::sort(ids.begin(), ids.end());
	for (uint32_t id : ids) {
		Creature* creature = getCreature(id);
		if (!creature || !creature->pendingFloorStep || now < creature->nextStepAt) {
			continue;
		}
		const auto [expected, destination] = *creature->pendingFloorStep;
		creature->pendingFloorStep.reset();
		if (creature->position != expected) {
			continue; // moved by a script meanwhile
		}
		if (!floorStep(*creature, destination) && creature->isPlayer()) {
			sendTextMessage(static_cast<Player&>(*creature), "The passage is blocked.", MessageType::Warning);
		}
	}
}

// Keeps the chunks around every player alive and frees the rest after the configured idle time.
void Game::updateChunks(TimePoint now)
{
	for (Player* player : players()) {
		// the client view plus the perspective offset of other floors and one chunk of look-ahead
		constexpr int KEEP_MARGIN = MAX_Z + Map::CHUNK_SIZE;
		g_map.markChunksActive(int(player->position.x) - VIEW_LEFT - KEEP_MARGIN,
		                       int(player->position.y) - VIEW_TOP - KEEP_MARGIN,
		                       int(player->position.x) + VIEW_RIGHT + KEEP_MARGIN,
		                       int(player->position.y) + VIEW_BOTTOM + KEEP_MARGIN, now);
	}
	if (const size_t unloaded = g_map.unloadIdleChunks(now, std::chrono::seconds(m_config.chunkUnloadDelaySeconds))) {
		log::debug("Unloaded {} idle chunks ({} still loaded)", unloaded, g_map.loadedChunkCount());
	}
}

// A walk key pressed during the previous step is executed as soon as the step ends.
void Game::processPendingWalks(TimePoint now)
{
	for (Player* player : players()) {
		if (player->pendingWalk && now >= player->nextStepAt && !player->pendingFloorStep) {
			const Direction direction = *player->pendingWalk;
			player->pendingWalk.reset();
			playerWalk(player->id(), direction);
		}
	}
}

// AI (targeting, path finding, Lua think) runs only for creatures some player can see: units nobody watches
// keep their state until a player comes close again.
bool Game::isSeenByAnyPlayer(const Creature& creature) { return !spectators(creature.position).empty(); }

void Game::thinkMonsters(TimePoint now)
{
	for (uint32_t id : monsterIds()) {
		Creature* creature = getCreature(id);
		if (creature && creature->isMonster() && isSeenByAnyPlayer(*creature)) {
			monsterThink(static_cast<Monster&>(*creature), now);
		}
	}
}

void Game::thinkNpcs(TimePoint now)
{
	for (uint32_t id : npcIds()) {
		Creature* creature = getCreature(id);
		if (!creature || !creature->isNpc()) {
			continue;
		}
		auto* npc = static_cast<Npc*>(creature);
		if (now >= npc->nextThinkAt && isSeenByAnyPlayer(*npc)) {
			npc->nextThinkAt = now + NPC_THINK_INTERVAL;
			m_scripts->onNpcThink(*npc);
		}
	}
}

// "think" creature events of creatures that registered any event, once per second.
void Game::thinkCreatureEvents(TimePoint now)
{
	std::vector<uint32_t> ids;
	for (auto& [id, creature] : m_creatures) {
		if (!creature->events.empty() && now >= creature->nextEventThinkAt) {
			ids.push_back(id);
		}
	}
	std::sort(ids.begin(), ids.end());
	for (uint32_t id : ids) {
		if (Creature* creature = getCreature(id)) {
			creature->nextEventThinkAt = now + CREATURE_EVENT_THINK_INTERVAL;
			m_scripts->onThink(*creature, int(CREATURE_EVENT_THINK_INTERVAL.count()));
		}
	}
}

// ---------------------------------------------------------------- accounts / login

bool Game::claimAccount(const std::string& login) { return m_onlineAccounts.insert(login).second; }
void Game::releaseAccount(const std::string& login) { m_onlineAccounts.erase(login); }

void Game::giveStarterItems(Player& player)
{
	for (const StarterItem& starter : m_config.starterItems) {
		if (m_items.get(starter.id) && starter.count > 0) {
			player.inventory.add(Item(starter.id, starter.count), m_items);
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
	auto player = createPlayer(std::move(sink), account);
	const auto position = findEnterPosition(*player);
	if (!position) {
		error = "No free spawn position.";
		return nullptr;
	}
	Player* raw = player.get();
	m_creatures[raw->id()] = std::move(player);
	placeCreature(*raw, *position);
	announceEnterWorld(*raw);
	m_scripts->onLogin(*raw);
	if (Player* entered = getPlayer(raw->id())) {
		scheduleRegen(*entered, now());
	}
	return getPlayer(raw->id());
}

std::unique_ptr<Player> Game::createPlayer(std::shared_ptr<ClientSink> sink, const Account& account)
{
	auto player = std::make_unique<Player>();
	player->info.id = m_nextPlayerId++;
	player->info.name = account.characterName;
	player->info.type = CreatureType::Player;
	player->info.outfit = account.outfit;
	player->info.stepMilliseconds = static_cast<uint16_t>(m_config.playerStepMilliseconds);
	player->sink = std::move(sink);
	player->accountLogin = account.login;
	return player;
}

// Saved position if valid and free (or a free tile near it), else near the map spawn.
std::optional<Position> Game::findEnterPosition(Player& player)
{
	const bool loaded = loadPlayer(player);
	startCarriedDecay(player);
	recalculateStats(player);
	player.health = std::clamp(player.health, 1, player.maxHealth);
	if (!loaded) {
		player.mana = player.maxMana; // a new character starts with full mana
	}
	player.mana = std::clamp(player.mana, 0, player.maxMana);
	player.info.health = player.healthPercent();
	if (!loaded || !Map::isValidPosition(player.position)) {
		player.position = g_map.spawn;
	}
	if (auto free = findFreePosition(player.position, 3)) {
		return free;
	}
	return findFreePosition(g_map.spawn, 6);
}

void Game::placeCreature(Creature& creature, const Position& position)
{
	creature.position = position;
	creature.placed = true;
	g_map.getOrCreateTile(position).addCreature(creature.id());
	g_map.indexCreature(creature.id(), position);
}

// EnterWorldResponse (sent by the game before the map), map, stats, and the spectators' view.
void Game::announceEnterWorld(Player& player)
{
	auto outgoingMessage = message(ServerOp::EnterWorldResponse);
	outgoingMessage.addByte(1);
	outgoingMessage.addString("");
	outgoingMessage.add<uint32_t>(player.id());
	outgoingMessage.addString(g_map.id);
	outgoingMessage.addString(g_map.name);
	player.send(std::move(outgoingMessage));
	sendFullMap(player, ServerOp::MapDescription);
	sendPlayerStats(player);
	sendInventory(player);
	sendEquipment(player);
	for (Player* spectator : spectators(player.position)) {
		if (spectator != &player) {
			sendCreatureAdd(*spectator, player);
		}
	}
	sendEffect(player.position, m_effects.login);
	log::info("Player {} entered world at {}", player.name(), player.position.str());
	sendTextMessage(player, "Welcome to " + g_map.name + ", " + player.name() + "!", MessageType::Event);
}

void Game::leaveWorld(uint32_t playerId)
{
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	m_scripts->onLogout(*player);
	player = getPlayer(playerId);
	if (!player) {
		return;
	}
	pauseCarriedDecay(*player); // the time left is saved with the items
	savePlayer(*player);
	cancelAttackTask(*player);
	cancelRegenTask(*player);
	clearTargetsOn(playerId);
	for (Player* spectator : spectators(player->position)) {
		if (spectator != player) {
			sendCreatureRemove(*spectator, *player);
		}
	}
	sendEffect(player->position, m_effects.logout);
	if (Tile* tile = g_map.getTile(player->position)) {
		tile->removeCreature(player->id());
	}
	g_map.unindexCreature(player->id(), player->position);
	log::info("Player {} left the world", player->name());
	player->sink.reset();
	m_creatures.erase(playerId);
}

// ---------------------------------------------------------------- lookups

Creature* Game::getCreature(uint32_t id)
{
	auto found = m_creatures.find(id);
	return found == m_creatures.end() ? nullptr : found->second.get();
}

Player* Game::getPlayer(uint32_t id)
{
	Creature* creature = getCreature(id);
	return creature && creature->isPlayer() ? static_cast<Player*>(creature) : nullptr;
}

Player* Game::getPlayerByName(const std::string& name)
{
	for (auto& [id, creature] : m_creatures) {
		if (creature->isPlayer() && creature->name() == name) {
			return static_cast<Player*>(creature.get());
		}
	}
	return nullptr;
}

std::vector<Player*> Game::players()
{
	std::vector<Player*> result;
	for (auto& [id, creature] : m_creatures) {
		if (creature->isPlayer()) {
			result.push_back(static_cast<Player*>(creature.get()));
		}
	}
	std::sort(result.begin(), result.end(), [](Player* first, Player* second) { return first->id() < second->id(); });
	return result;
}

std::vector<uint32_t> Game::npcIds() const
{
	std::vector<uint32_t> result;
	for (auto& [id, creature] : m_creatures) {
		if (creature->isNpc()) {
			result.push_back(id);
		}
	}
	std::sort(result.begin(), result.end());
	return result;
}

std::vector<uint32_t> Game::monsterIds() const
{
	std::vector<uint32_t> result;
	for (auto& [id, creature] : m_creatures) {
		if (creature->isMonster()) {
			result.push_back(id);
		}
	}
	std::sort(result.begin(), result.end());
	return result;
}

CreatureEncoder Game::creatureEncoder(Player& viewer)
{
	return {[this](uint32_t id) -> const CreatureInfo* {
		        Creature* creature = getCreature(id);
		        return creature ? &creature->info : nullptr;
	        },
	        [this, &viewer](NetworkMessage& outgoingMessage, const CreatureInfo& creature) {
		        writeCreatureFor(outgoingMessage, viewer, creature);
	        }};
}

void Game::writeCreatureFor(NetworkMessage& outgoingMessage, Player& viewer, const CreatureInfo& creature)
{
	if (viewer.knownCreatures.contains(creature.id)) {
		writeCreature(outgoingMessage, creature, true);
		return;
	}
	const uint32_t forget = viewer.knownCreatures.add(
	    creature.id,
	    [&](uint32_t id) {
		    const Creature* known = getCreature(id);
		    return !known || !canSee(viewer.position, known->position);
	    },
	    viewer.id());
	writeCreature(outgoingMessage, creature, false, forget);
}

std::vector<Player*> Game::spectators(const Position& position)
{
	// A viewer up to 7 floors away (surface) sees with an offset of up to 7 tiles.
	constexpr int MAX_SEARCH_RADIUS = 8;
	std::vector<Player*> out;
	g_map.forEachCreatureIn(int(position.x) - VIEW_RIGHT - MAX_SEARCH_RADIUS,
	                        int(position.y) - VIEW_BOTTOM - MAX_SEARCH_RADIUS,
	                        int(position.x) + VIEW_LEFT + MAX_SEARCH_RADIUS,
	                        int(position.y) + VIEW_TOP + MAX_SEARCH_RADIUS, 0, MAX_Z, [&](uint32_t id) {
		                        Player* player = getPlayer(id);
		                        if (player && canSee(player->position, position)) {
			                        out.push_back(player);
		                        }
	                        });
	std::sort(out.begin(), out.end(), [](Player* first, Player* second) { return first->id() < second->id(); });
	return out;
}

std::optional<Position> Game::findFreePosition(const Position& around, int radius)
{
	for (int ring = 0; ring <= radius; ++ring) {
		for (int deltaY = -ring; deltaY <= ring; ++deltaY) {
			for (int deltaX = -ring; deltaX <= ring; ++deltaX) {
				if (std::max(std::abs(deltaX), std::abs(deltaY)) != ring) {
					continue;
				}
				const int x = around.x + deltaX, y = around.y + deltaY;
				if (x < 0 || y < 0 || x > 0xFFFF || y > 0xFFFF) {
					continue;
				}
				Position position{uint16_t(x), uint16_t(y), around.z};
				if (!Map::isValidPosition(position)) {
					continue;
				}
				const Tile* tile = g_map.getTile(position);
				if (tile && tile->isFree(m_items)) {
					return position;
				}
			}
		}
	}
	return std::nullopt;
}

// ---------------------------------------------------------------- outgoing helpers

void Game::sendCreatureAdd(Player& to, const Creature& creature)
{
	auto outgoingMessage = message(ServerOp::CreatureAdd);
	outgoingMessage.addPosition(creature.position);
	writeCreatureFor(outgoingMessage, to, creature.info);
	to.send(std::move(outgoingMessage));
}

void Game::sendCreatureRemove(Player& to, const Creature& creature)
{
	auto outgoingMessage = message(ServerOp::CreatureRemove);
	outgoingMessage.add<uint32_t>(creature.id());
	to.send(std::move(outgoingMessage));
}

void Game::sendFullMap(Player& player, ServerOp operation)
{
	auto outgoingMessage = message(operation);
	outgoingMessage.addPosition(player.position);
	encodeArea(outgoingMessage, g_map, int(player.position.x) - VIEW_LEFT, int(player.position.y) - VIEW_TOP,
	           player.position.z, VIEW_WIDTH, VIEW_HEIGHT, creatureEncoder(player));
	player.send(std::move(outgoingMessage));
}

void Game::sendMapSlice(Player& player, Direction direction)
{
	int originX = int(player.position.x) - VIEW_LEFT;
	int originY = int(player.position.y) - VIEW_TOP;
	int areaWidth = VIEW_WIDTH;
	int areaHeight = VIEW_HEIGHT;
	switch (direction) {
		case Direction::North:
			areaHeight = 1;
			break;
		case Direction::South:
			originY = int(player.position.y) + VIEW_BOTTOM;
			areaHeight = 1;
			break;
		case Direction::East:
			originX = int(player.position.x) + VIEW_RIGHT;
			areaWidth = 1;
			break;
		case Direction::West:
			areaWidth = 1;
			break;
	}
	auto outgoingMessage = message(ServerOp::MapSlice);
	outgoingMessage.addPosition(player.position);
	outgoingMessage.add<uint32_t>(static_cast<uint32_t>(originX));
	outgoingMessage.add<uint32_t>(static_cast<uint32_t>(originY));
	outgoingMessage.addByte(static_cast<uint8_t>(areaWidth));
	outgoingMessage.addByte(static_cast<uint8_t>(areaHeight));
	encodeArea(outgoingMessage, g_map, originX, originY, player.position.z, areaWidth, areaHeight,
	           creatureEncoder(player));
	player.send(std::move(outgoingMessage));
}

void Game::sendTileUpdate(const Position& position)
{
	const Tile* tile = g_map.getTile(position);
	for (Player* spectator : spectators(position)) {
		auto outgoingMessage = message(ServerOp::TileUpdate);
		outgoingMessage.addPosition(position);
		if (tile) {
			writeTileContent(outgoingMessage, *tile, creatureEncoder(*spectator));
		} else {
			Tile empty(position);
			writeTileContent(outgoingMessage, empty, {});
		}
		spectator->send(std::move(outgoingMessage));
	}
}

void Game::sendEffect(const Position& position, std::optional<EffectId> effect)
{
	if (!effect) {
		return;
	}
	for (Player* spectator : spectators(position)) {
		auto outgoingMessage = message(ServerOp::MagicEffect);
		outgoingMessage.addPosition(position);
		outgoingMessage.addByte(*effect);
		spectator->send(std::move(outgoingMessage));
	}
}

void Game::sendDistanceEffect(const Position& from, const Position& to, MissileId missile)
{
	std::vector<Player*> viewers = stepSpectators(from, to);
	for (Player* viewer : viewers) {
		auto outgoingMessage = message(ServerOp::DistanceEffect);
		outgoingMessage.addPosition(from);
		outgoingMessage.addPosition(to);
		outgoingMessage.addByte(missile);
		viewer->send(std::move(outgoingMessage));
	}
}

void Game::sendTextMessage(Player& player, const std::string& text, MessageType type)
{
	auto outgoingMessage = message(ServerOp::TextMessage);
	outgoingMessage.addByte(static_cast<uint8_t>(type));
	outgoingMessage.addString(text.substr(0, 1024));
	player.send(std::move(outgoingMessage));
}

void Game::broadcast(const std::string& text)
{
	for (Player* player : players()) {
		sendTextMessage(*player, text, MessageType::Event);
	}
}

// ---------------------------------------------------------------- movement

void Game::moveCreature(Creature& creature, const Position& newPosition, MoveKind kind)
{
	const Position oldPosition = creature.position;
	const std::vector<Player*> oldSpectators = spectators(oldPosition);
	relocate(creature, newPosition);
	if (kind == MoveKind::Teleport) {
		announceTeleport(creature, oldPosition, oldSpectators);
	} else {
		announceStep(creature, oldPosition, kind);
	}
	loseTargetsOutOfSight(creature, oldSpectators);
}

void Game::relocate(Creature& creature, const Position& newPosition)
{
	if (Tile* tile = g_map.getTile(creature.position)) {
		tile->removeCreature(creature.id());
	}
	g_map.unindexCreature(creature.id(), creature.position);
	creature.position = newPosition;
	g_map.getOrCreateTile(newPosition).addCreature(creature.id());
	g_map.indexCreature(creature.id(), newPosition);
}

void Game::sendCreatureMove(Player& to, const Creature& creature, const Position& from, MoveKind kind)
{
	auto outgoingMessage = message(ServerOp::CreatureMove);
	outgoingMessage.add<uint32_t>(creature.id());
	outgoingMessage.addPosition(from);
	outgoingMessage.addPosition(creature.position);
	outgoingMessage.addByte(uint8_t(creature.info.direction));
	// a step of 0 ms: the client shows the creature at its new position at once
	outgoingMessage.add<uint16_t>(kind == MoveKind::Instant ? 0 : creature.info.stepMilliseconds);
	to.send(std::move(outgoingMessage));
}

// Players that see either end of a move (each once).
std::vector<Player*> Game::stepSpectators(const Position& from, const Position& to)
{
	std::vector<Player*> all = spectators(from);
	for (Player* player : spectators(to)) {
		if (std::find(all.begin(), all.end(), player) == all.end()) {
			all.push_back(player);
		}
	}
	return all;
}

// Walk or floor step: animated move for those who see both ends, add/remove for the others.
void Game::announceStep(Creature& creature, const Position& oldPosition, MoveKind kind)
{
	for (Player* spectator : stepSpectators(oldPosition, creature.position)) {
		if (spectator == &creature) {
			announceOwnStep(*spectator, oldPosition, kind);
			continue;
		}
		const bool seeOld = canSee(spectator->position, oldPosition),
		           seeNew = canSee(spectator->position, creature.position);
		if (seeOld && seeNew) {
			sendCreatureMove(*spectator, creature, oldPosition, kind);
		} else if (seeOld) {
			sendCreatureRemove(*spectator, creature);
		} else if (seeNew) {
			sendCreatureAdd(*spectator, creature);
		}
	}
}

// The moving player gets the move plus the new map part (a whole floor after a floor step).
void Game::announceOwnStep(Player& player, const Position& oldPosition, MoveKind kind)
{
	sendCreatureMove(player, player, oldPosition, kind);
	if (kind == MoveKind::FloorStep || kind == MoveKind::Instant) {
		player.pendingWalk.reset();
		sendFullMap(player, ServerOp::FloorChange);
	} else {
		sendMapSlice(player, player.info.direction);
	}
}

void Game::announceTeleport(Creature& creature, const Position& oldPosition, const std::vector<Player*>& oldSpectators)
{
	for (Player* spectator : oldSpectators) {
		if (spectator != &creature) {
			sendCreatureRemove(*spectator, creature);
		}
	}
	sendEffect(oldPosition, m_effects.teleportFrom);
	if (creature.isPlayer()) {
		sendTeleportedMap(static_cast<Player&>(creature), oldPosition);
	}
	for (Player* spectator : spectators(creature.position)) {
		if (spectator != &creature) {
			sendCreatureAdd(*spectator, creature);
		}
	}
	sendEffect(creature.position, m_effects.teleportTo);
}

void Game::sendTeleportedMap(Player& player, const Position& oldPosition)
{
	player.pendingWalk.reset();
	sendFullMap(player, oldPosition.z != player.position.z ? ServerOp::FloorChange : ServerOp::MapDescription);
}

bool Game::walkCreature(Creature& creature, Direction direction)
{
	if (!creature.placed) {
		return false;
	}
	const Position destination = creature.position.moved(direction);
	const Tile* tile =
	    destination != creature.position && Map::isValidPosition(destination) ? g_map.getTile(destination) : nullptr;
	bool ok = tile && tile->isFree(m_items);
	if (ok && creature.isNpc()) {
		// NPCs never use transitions and stay inside their wander area
		auto& npc = static_cast<Npc&>(creature);
		if (tile->transitionItem() || std::abs(int(destination.x) - int(npc.home.x)) > npc.wanderRadius ||
		    std::abs(int(destination.y) - int(npc.home.y)) > npc.wanderRadius) {
			ok = false;
		}
	}
	if (ok && creature.isMonster() && (tile->transitionItem() || isProtectionZone(destination))) {
		ok = false;
	}
	if (!ok || creature.pendingFloorStep) {
		return false;
	}
	const Position from = creature.position;
	creature.info.direction = direction;
	moveCreature(creature, destination, MoveKind::Step);
	creature.nextStepAt = now() + std::chrono::milliseconds(creature.info.stepMilliseconds);
	afterStep(creature, from);
	return true;
}

void Game::afterStep(Creature& movedCreature, const Position& from)
{
	const uint32_t id = movedCreature.id();
	const Position position = movedCreature.position;
	if (movedCreature.isPlayer()) {
		m_scripts->onMove(static_cast<Player&>(movedCreature), from, position);
	}
	Creature* creature = getCreature(id);
	if (!creature || creature->position != position) {
		return; // a script moved or removed it
	}
	const Tile* tile = g_map.getTile(position);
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
		m_scripts->onStepIn(*creature, item, position);
		creature = getCreature(id);
		if (!creature || creature->position != position) {
			return;
		}
	}
	tile = g_map.getTile(position);
	if (const Item* transitionItem = tile ? tile->transitionItem() : nullptr;
	    transitionItem && creature->isPlayer() && transitionTriggersOnStep(transitionItem->transition->type)) {
		const Transition transition = *transitionItem->transition;
		performTransition(static_cast<Player&>(*creature), transition, from, true);
	}
}

// Stairs, holes and ladders move the creature like a normal step (walk animation, no teleport
// effects); the client interpolates across floors using the perspective offset.
static bool isFloorStepTransition(const Transition& transition)
{
	return transition.type == TransitionType::Stairs || transition.type == TransitionType::FloorChange ||
	       transition.type == TransitionType::Ladder;
}

bool Game::floorStep(Creature& creature, const Position& destination, bool instant)
{
	if (!creature.placed || !Map::isValidPosition(destination)) {
		return false;
	}
	auto free = findFreePosition(destination, 1);
	if (!free) {
		return false;
	}
	// perspective-adjusted distance: a floor up shifts the view by one tile; long jumps fall back to teleports
	const Position from = creature.position;
	const int deltaZ = int(free->z) - int(creature.position.z);
	const int offsetX = int(free->x) - int(creature.position.x) + deltaZ,
	          offsetY = int(free->y) - int(creature.position.y) + deltaZ;
	if (std::max(std::abs(offsetX), std::abs(offsetY)) > 2) {
		moveCreature(creature, *free, MoveKind::Teleport);
	} else if (instant) {
		moveCreature(creature, *free, MoveKind::Instant);
	} else {
		moveCreature(creature, *free, MoveKind::FloorStep);
	}
	creature.nextStepAt = now() + std::chrono::milliseconds(creature.info.stepMilliseconds);
	if (creature.isPlayer()) {
		m_scripts->onMove(static_cast<Player&>(creature), from, creature.position);
	}
	return true;
}

bool Game::performTransition(Player& player, const Transition& transition, const Position& from, bool deferred)
{
	const uint32_t id = player.id();
	if (!m_scripts->callbackTransition(player, transition, from)) {
		return false;
	}
	Player* livingPlayer = getPlayer(id);
	if (!livingPlayer) {
		return false;
	}
	if (isFloorStepTransition(transition)) {
		if (deferred) {
			livingPlayer->pendingFloorStep = std::make_pair(livingPlayer->position, transition.destination);
			return true;
		}
		// climbing a ladder must not look like a walk: floors are shifted one tile on screen
		if (!floorStep(*livingPlayer, transition.destination, transition.type == TransitionType::Ladder)) {
			sendTextMessage(*livingPlayer, "The passage is blocked.", MessageType::Warning);
			return false;
		}
		return true;
	}
	if (!teleportCreature(*livingPlayer, transition.destination)) {
		sendTextMessage(*livingPlayer, "The passage is blocked.", MessageType::Warning);
		return false;
	}
	return true;
}

bool Game::teleportCreature(Creature& creature, const Position& destination)
{
	if (!creature.placed || !Map::isValidPosition(destination)) {
		return false;
	}
	auto free = findFreePosition(destination, 2);
	if (!free) {
		return false;
	}
	creature.pendingFloorStep.reset();
	moveCreature(creature, *free, MoveKind::Teleport);
	creature.nextStepAt = now() + std::chrono::milliseconds(creature.info.stepMilliseconds);
	return true;
}

void Game::turnCreature(Creature& creature, Direction direction)
{
	if (creature.info.direction == direction) {
		return;
	}
	creature.info.direction = direction;
	for (Player* spectator : spectators(creature.position)) {
		auto outgoingMessage = message(ServerOp::CreatureTurn);
		outgoingMessage.add<uint32_t>(creature.id());
		outgoingMessage.addByte(uint8_t(direction));
		spectator->send(std::move(outgoingMessage));
	}
}

void Game::creatureSay(Creature& creature, const std::string& text)
{
	for (Player* spectator : spectators(creature.position)) {
		auto outgoingMessage = message(ServerOp::CreatureSay);
		outgoingMessage.add<uint32_t>(creature.id());
		outgoingMessage.addString(creature.name());
		outgoingMessage.addPosition(creature.position);
		outgoingMessage.addString(text);
		spectator->send(std::move(outgoingMessage));
	}
}

// ---------------------------------------------------------------- player requests

void Game::playerWalk(uint32_t playerId, Direction direction)
{
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	if (now() < player->nextStepAt || player->pendingFloorStep) {
		player->pendingWalk = direction; // queue a single step (walk queue of depth 1)
		return;
	}
	if (!walkCreature(*player, direction)) {
		if ((player = getPlayer(playerId))) {
			turnCreature(*player, direction);
			auto outgoingMessage = message(ServerOp::CancelWalk);
			outgoingMessage.addByte(uint8_t(player->info.direction));
			player->send(std::move(outgoingMessage));
		}
	}
}

void Game::playerTurn(uint32_t playerId, Direction direction)
{
	if (Player* player = getPlayer(playerId)) {
		turnCreature(*player, direction);
	}
}

// "You see <name>. <description> (<attributes>)", passed through the onLook callbacks.
std::string Game::lookText(Player& player, const Item& item, const std::optional<Position>& position)
{
	const ItemType* type = m_items.get(item.typeId);
	std::string text = "You see " + (item.count > 1 ? std::to_string(item.count) + " " : std::string()) +
	                   (type ? type->name : std::string("something")) + ".";
	if (type && !type->description.empty()) {
		text += " " + type->description;
	}
	if (type) {
		const ItemAttributes& attributes = type->attributes;
		std::string stats;
		const auto add = [&](const char* label, int value) {
			if (value != 0) {
				stats +=
				    (stats.empty() ? "" : ", ") + std::string(label) + (value > 0 ? " +" : " ") + std::to_string(value);
			}
		};
		add("attack", attributes.attack);
		add("defense", attributes.defense);
		add("armor", attributes.armor);
		add("health", attributes.maxHealth);
		add("speed", attributes.speed);
		if (attributes.slot) {
			text += " It is worn on the " + std::string(equipSlotName(*attributes.slot)) +
			        (stats.empty() ? "." : " (" + stats + ").");
		}
	}
	return m_scripts->callbackLook(player, item, position, text);
}

void Game::playerUse(uint32_t playerId, const Position& position)
{
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	if (!position.isAdjacent(player->position)) {
		sendTextMessage(*player, "You are too far away.", MessageType::Warning);
		return;
	}
	const Tile* tile = g_map.getTile(position);
	if (!tile || tile->items().empty()) {
		return;
	}
	if (position != player->position) {
		turnCreature(*player, directionTo(player->position, position));
	}
	if (const Item* transitionItem = tile->transitionItem();
	    transitionItem && transitionItem->transition->type == TransitionType::Ladder) {
		// the target follows from the ladder's own position (the stored destination is not used)
		Transition transition = *transitionItem->transition;
		const std::optional<Position> target = transitionTarget(transition, position);
		if (!target) {
			sendTextMessage(*player, "The passage is blocked.", MessageType::Warning);
			return;
		}
		transition.destination = *target;
		performTransition(*player, transition, player->position, false);
		return;
	}
	// the item with an action id, else the top item
	const Item* used = tile->actionItem();
	const Item item = used ? *used : tile->items().back();
	if (m_scripts->onUse(*player, item, position, ItemLocation::world(position, item.typeId))) {
		return;
	}
	if ((player = getPlayer(playerId))) {
		sendTextMessage(*player, lookText(*player, tile->items().back(), position), MessageType::Look);
	}
}

void Game::playerSay(uint32_t playerId, const std::string& raw)
{
	Player* player = getPlayer(playerId);
	if (!player) {
		return;
	}
	std::string text;
	for (unsigned char character : raw.substr(0, 255)) {
		if (character >= 32) {
			text.push_back(char(character));
		}
	}
	if (text.empty()) {
		return;
	}
	if (m_scripts->onSay(*player, text)) {
		return;
	}
	if (!(player = getPlayer(playerId))) {
		return;
	}
	if (const Spell* spell = m_scripts->findSpell(text)) {
		castSpell(*player, *spell);
		return;
	}
	creatureSay(*player, text);
	for (uint32_t id : npcIds()) {
		auto* npc = static_cast<Npc*>(getCreature(id));
		player = getPlayer(playerId);
		if (!npc || !player || npc->position.z != player->position.z) {
			continue;
		}
		if (std::max(std::abs(int(npc->position.x) - int(player->position.x)),
		             std::abs(int(npc->position.y) - int(player->position.y))) <= 3) {
			m_scripts->onNpcHear(*npc, *player, text);
		}
	}
}

// ---------------------------------------------------------------- npcs / creatures

Npc* Game::createNpc(const std::string& name, uint16_t outfit, const Position& position)
{
	auto free = findFreePosition(position, 2);
	if (!free) {
		return nullptr;
	}
	auto npc = std::make_unique<Npc>();
	npc->info.id = m_nextNpcId++;
	npc->info.name = name.substr(0, 32);
	npc->info.type = CreatureType::Npc;
	npc->info.outfit = outfit;
	npc->info.stepMilliseconds = 500;
	npc->home = *free;
	Npc* raw = npc.get();
	m_creatures[raw->id()] = std::move(npc);
	placeCreature(*raw, *free);
	for (Player* spectator : spectators(raw->position)) {
		sendCreatureAdd(*spectator, *raw);
	}
	return raw;
}

void Game::removeNpc(uint32_t id)
{
	Creature* creature = getCreature(id);
	if (creature && creature->isNpc()) {
		removeCreature(id);
	}
}

void Game::removeCreature(uint32_t id)
{
	Creature* creature = getCreature(id);
	if (!creature || creature->isPlayer()) {
		return;
	}
	for (Player* spectator : spectators(creature->position)) {
		sendCreatureRemove(*spectator, *creature);
	}
	if (Tile* tile = g_map.getTile(creature->position)) {
		tile->removeCreature(id);
	}
	g_map.unindexCreature(id, creature->position);
	creature->placed = false;
	if (creature->isNpc()) {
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
	for (Player* player : players()) {
		recalculateStats(*player);
		sendPlayerStats(*player);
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
