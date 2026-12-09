// End-to-end test: real TCP server + two headless clients speaking the binary protocol.
// Scenario: login -> receive map -> walk (slices) -> see other player -> collision -> floor change
//           -> ladder/hole -> map change -> return -> Lua events.
#include <boost/asio.hpp>
#include <deque>
#include <fstream>
#include <gtest/gtest.h>
#define SOL_ALL_SAFETIES_ON 1
#define SOL_LUAJIT 1
#include "ClientWorld.h"
#include "Core/Paths.h"
#include "Game.h"
#include "Network/Connection.h"
#include "ScriptEngine.h"
#include "Server.h"

#include <queue>
#include <sol/sol.hpp>

using namespace g2d;
namespace asio = boost::asio;
using namespace std::chrono_literals;

namespace {

struct TestClient
{
	asio::io_context& io;
	std::shared_ptr<Connection> conn;
	ClientWorld world;
	std::vector<ServerOp> ops;
	bool closed = false;
	bool loginOk = false, loginFailed = false, inWorld = false;
	std::string character, lastError;
	size_t lastSliceBytes = 0, lastFullMapBytes = 0;

	std::shared_ptr<bool> alive = std::make_shared<bool>(true);

	TestClient(asio::io_context& io, const ItemTypes& types, const Assets& assets) : io(io), world(types, assets) {}
	~TestClient()
	{
		*alive = false;
		if (conn) {
			conn->close("test client destroyed");
		}
	}

	void connect(uint16_t port)
	{
		asio::ip::tcp::socket s(io);
		s.connect({asio::ip::make_address("127.0.0.1"), port});
		conn = std::make_shared<Connection>(std::move(s));
		conn->start(
		    [this, alive = alive](std::vector<uint8_t>&& m) {
			    if (*alive) {
				    onMessage(m);
			    }
		    },
		    [this, alive = alive](const std::string&) {
			    if (*alive) {
				    closed = true;
			    }
		    });
	}
	void send(NetworkMessage&& m) { conn->send(std::move(m.data())); }
	void login(const std::string& name, const std::string& pw)
	{
		auto w = message(ClientOp::LoginRequest);
		w.add<uint16_t>(PROTOCOL_VERSION);
		w.addString(name);
		w.addString(pw);
		send(std::move(w));
	}
	void onMessage(std::vector<uint8_t>& m)
	{
		NetworkMessage r(m);
		const auto op = static_cast<ServerOp>(r.getOpcode());
		ops.push_back(op);
		switch (op) {
			case ServerOp::LoginResponse:
				if (r.getByte()) {
					loginOk = true;
					r.getString();
					character = r.getString();
				} else {
					loginFailed = true;
					lastError = r.getString();
				}
				return;
			case ServerOp::CharacterData:
				return;
			case ServerOp::EnterWorldResponse:
				if (r.getByte()) {
					r.getString();
					world.selfId = r.get<uint32_t>();
					world.mapId = r.getString();
					world.mapName = r.getString();
					inWorld = true;
				} else {
					lastError = r.getString();
				}
				return;
			case ServerOp::Pong:
			case ServerOp::Disconnect:
				return;
			case ServerOp::MapSlice:
				lastSliceBytes = m.size();
				break;
			case ServerOp::MapDescription:
			case ServerOp::FloorChange:
				lastFullMapBytes = m.size();
				break;
			default:
				break;
		}
		ASSERT_TRUE(world.handle(op, r)) << "unhandled opcode " << int(op);
	}
	size_t count(ServerOp op) const { return std::count(ops.begin(), ops.end(), op); }
};

class World : public ::testing::Test
{
protected:
	void SetUp() override
	{
		config.root = findDataRoot();
		config.port = 0;
		config.playerStepMs = 60;
		config.spawnMonsters = false;                       // tests create the monsters they need
		config.starterItems = {{64, 50}, {66, 3}, {67, 1}}; // coins, potions, sword
		playersDir = std::filesystem::temp_directory_path() / "g2d_test_players";
		std::filesystem::remove_all(playersDir);
		config.playersDir = playersDir.string();
		// own accounts, independent of Data/accounts.txt (which is meant to be edited by hand)
		auto res = accounts.parse(
		    "test@example.com|TestPassword123|Knight|0\n"
		    "player2@example.com|AnotherPassword456|Mage|1\n"
		    "player3@example.com|ThirdPassword789|Ranger|3\n");
		ASSERT_TRUE(res.ok) << res.error;
		ASSERT_TRUE(res.warnings.empty());
		game = std::make_unique<Game>(io, config);
		std::string err;
		ASSERT_TRUE(game->init(err)) << err;
		ASSERT_EQ(game->scripts().errorCount(), 0u);
		server = std::make_unique<Server>(io, *game, accounts, config);
		ASSERT_TRUE(server->listen(err)) << err;
		game->start();
	}
	void TearDown() override
	{
		if (game) {
			game->shutdown();
		}
		if (server) {
			server->stop();
		}
		io.run_for(200ms);
		server.reset();
		game.reset();
		std::filesystem::remove_all(playersDir);
	}

	template <class P>
	bool pump(P pred, std::chrono::milliseconds timeout = 5000ms)
	{
		const auto end = std::chrono::steady_clock::now() + timeout;
		while (!pred()) {
			if (std::chrono::steady_clock::now() > end) {
				return false;
			}
			io.run_for(5ms);
		}
		return true;
	}

	std::unique_ptr<TestClient> enter(const std::string& name, const std::string& pw)
	{
		auto c = std::make_unique<TestClient>(io, game->items(), game->assets());
		c->connect(server->port());
		c->login(name, pw);
		EXPECT_TRUE(pump([&] { return c->loginOk || c->loginFailed; }));
		if (!c->loginOk) {
			return c;
		}
		c->send(message(ClientOp::EnterWorldRequest));
		EXPECT_TRUE(pump([&] { return c->inWorld && c->world.hasMap; }));
		return c;
	}

	// One validated step through the server. Returns true if the server moved us.
	bool step(TestClient& c, Direction d)
	{
		const Position before = c.world.center;
		const size_t cancels = c.count(ServerOp::CancelWalk);
		auto w = message(ClientOp::Walk);
		w.addByte(uint8_t(d));
		c.send(std::move(w));
		pump([&] { return c.world.center != before || c.count(ServerOp::CancelWalk) > cancels; }, 3000ms);
		io.run_for(10ms);
		return c.world.center != before;
	}

	// BFS over the authoritative map, walking step by step; avoids triggering transitions on the way.
	bool walkTo(TestClient& c, const Position& target)
	{
		for (int attempt = 0; attempt < 200; ++attempt) {
			const Position cur = c.world.center;
			if (cur == target) {
				return true;
			}
			Map* map = &game->map();
			if (cur.z != target.z) {
				return false;
			}
			std::unordered_map<Position, Position, PositionHash> prev;
			std::deque<Position> q{cur};
			prev[cur] = cur;
			bool found = false;
			while (!q.empty() && !found) {
				Position p = q.front();
				q.pop_front();
				for (int d = 0; d < 4; ++d) {
					Position n = p.moved(Direction(d));
					if (n == p || prev.count(n) || !Map::isValidPosition(n)) {
						continue;
					}
					const Tile* t = map->getTile(n);
					if (!t || !t->isWalkable(game->items())) {
						continue;
					}
					if (n != target && (t->transitionItem() || t->hasCreatures())) {
						continue;
					}
					prev[n] = p;
					if (n == target) {
						found = true;
						break;
					}
					q.push_back(n);
				}
			}
			if (!found) {
				return false;
			}
			Position n = target;
			while (prev[n] != cur) {
				n = prev[n];
			}
			step(c, directionTo(cur, n));
			if (c.world.center.z != cur.z) {
				return c.world.center == target || true;
			}
		}
		return c.world.center == target;
	}

	asio::io_context io;
	ServerConfig config;
	AccountStore accounts;
	std::unique_ptr<Game> game;
	std::unique_ptr<Server> server;
	std::filesystem::path playersDir;
};

} // namespace

TEST_F(World, LoginRejectsBadCredentialsAndDuplicates)
{
	auto bad = enter("test@example.com", "WrongPassword");
	EXPECT_TRUE(bad->loginFailed);
	EXPECT_EQ(bad->lastError, "Invalid login or password.");
	auto bad2 = enter("nobody@example.com", "TestPassword123");
	EXPECT_EQ(bad2->lastError, "Invalid login or password."); // same message: does not reveal which part was wrong

	auto a = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(a->inWorld);
	EXPECT_EQ(a->character, "Knight");
	auto dup = enter("TEST@example.com", "TestPassword123");
	EXPECT_TRUE(dup->loginFailed);
	EXPECT_EQ(dup->lastError, "This account is already logged in.");
}

TEST_F(World, FullScenario)
{
	auto a = enter("test@example.com", "TestPassword123");
	auto b = enter("player2@example.com", "AnotherPassword456");
	ASSERT_TRUE(a->inWorld && b->inWorld);
	EXPECT_EQ(a->world.mapId, "world");
	const size_t fullBytes = a->lastFullMapBytes;
	EXPECT_GT(fullBytes, 500u);

	// each player sees the other
	ASSERT_TRUE(pump(
	    [&] { return a->world.creatures().count(b->world.selfId) && b->world.creatures().count(a->world.selfId); }));

	// walking: only slices are sent, much smaller than the full description
	const Position start = a->world.center;
	const size_t fullMaps = a->count(ServerOp::MapDescription);
	ASSERT_TRUE(walkTo(*a, {14, 13, 7})) << a->world.center.str();
	EXPECT_GT(a->world.slicesReceived, 0u);
	EXPECT_EQ(a->count(ServerOp::MapDescription), fullMaps);
	EXPECT_LT(a->lastSliceBytes, fullBytes / 4);
	for (auto& [p, t] : a->world.tiles()) {
		EXPECT_TRUE(canSee(a->world.center, p));
	}
	(void)start;

	// B sees A's movement
	ASSERT_TRUE(pump([&] {
		auto& cs = b->world.creatures();
		auto it = cs.find(a->world.selfId);
		return it != cs.end() && it->second.pos == a->world.center;
	}));

	// collision: the house wall at (12,10)
	ASSERT_TRUE(walkTo(*a, {12, 11, 7}));
	EXPECT_FALSE(step(*a, Direction::North));
	EXPECT_EQ(a->world.center, (Position{12, 11, 7}));
	EXPECT_GE(a->count(ServerOp::CancelWalk), 1u);

	// stairs up into the tower (31,6,7) -> floor 6: a walk, not a teleport
	const size_t effectsBefore = a->count(ServerOp::MagicEffect);
	ASSERT_TRUE(walkTo(*a, {31, 6, 7}));
	ASSERT_TRUE(pump([&] { return a->world.center.z == 6; })) << a->world.center.str();
	EXPECT_EQ(a->world.center, (Position{32, 6, 6}));
	EXPECT_GE(a->count(ServerOp::FloorChange), 1u);
	EXPECT_EQ(a->count(ServerOp::MagicEffect), effectsBefore); // no teleport/puff effects
	{
		const auto* self = a->world.self();
		ASSERT_NE(self, nullptr);
		EXPECT_EQ(self->from, (Position{31, 6, 7})); // the client animates the step across floors
		EXPECT_GT(self->walkMs, 0);
	}
	// stairs down (32,7,6) -> back to floor 7, in front of the stairs up
	ASSERT_TRUE(walkTo(*a, {32, 7, 6}));
	ASSERT_TRUE(pump([&] { return a->world.center.z == 7; }));
	EXPECT_EQ(a->world.center, (Position{31, 7, 7}));

	// hole into the cave and ladder back up (ladder is "used", not stepped)
	ASSERT_TRUE(walkTo(*a, {14, 21, 7}));
	ASSERT_TRUE(pump([&] { return a->world.center.z == 8; }));
	EXPECT_EQ(a->world.center, (Position{13, 20, 8}));
	for (auto& [p, t] : a->world.tiles()) {
		EXPECT_GE(p.z, 6); // underground view: floors z-2..z+2
	}
	ASSERT_TRUE(walkTo(*a, {15, 21, 8}));
	{
		auto w = message(ClientOp::Use);
		w.addPosition({15, 21, 8});
		a->send(std::move(w));
	}
	ASSERT_TRUE(pump([&] { return a->world.center.z == 7; }));
	EXPECT_EQ(a->world.center, (Position{15, 22, 7}));

	// one world map: the road east of town leads straight into the forest, streamed in slices only
	const size_t descriptionsBefore = a->count(ServerOp::MapDescription);
	ASSERT_TRUE(walkTo(*a, {52, 16, 7})) << a->world.center.str();
	EXPECT_EQ(a->count(ServerOp::MapDescription), descriptionsBefore);
	EXPECT_EQ(a->world.mapId, "world");
	EXPECT_EQ(a->world.creatures().count(b->world.selfId), 0u);
	ASSERT_TRUE(pump([&] { return b->world.creatures().count(a->world.selfId) == 0; })); // B lost sight of A
	ASSERT_TRUE(walkTo(*a, {38, 14, 7})) << a->world.center.str();
	EXPECT_EQ(a->count(ServerOp::MapDescription), descriptionsBefore);

	// Lua reacted to world events
	Player* pa = game->getPlayerByName("Knight");
	ASSERT_NE(pa, nullptr);
	EXPECT_EQ(pa->storage["logins"], 1);
	EXPECT_GT(pa->storage["steps"], 20);
	EXPECT_EQ(game->scripts().errorCount(), 0u);
	EXPECT_EQ(game->npcIds().size(), 2u);

	// B walks next to A and both still see each other after the round trip
	ASSERT_TRUE(walkTo(*b, {36, 14, 7}));
	ASSERT_TRUE(pump([&] { return a->world.creatures().count(b->world.selfId) == 1; }));

	// chat + Lua command
	{
		auto w = message(ClientOp::Say);
		w.addString("!steps");
		a->send(std::move(w));
	}
	ASSERT_TRUE(pump([&] {
		for (auto& l : a->world.chat) {
			if (l.text.find("You walked") == 0) {
				return true;
			}
		}
		return false;
	}));

	// script reload keeps the server running
	EXPECT_TRUE(game->reloadScripts());
	EXPECT_EQ(game->npcIds().size(), 2u);
}

TEST_F(World, ProtocolViolationDisconnects)
{
	auto c = std::make_unique<TestClient>(io, game->items(), game->assets());
	c->connect(server->port());
	auto w = message(ClientOp::Walk); // walk before login
	w.addByte(0);
	c->send(std::move(w));
	EXPECT_TRUE(pump([&] { return c->closed; }));
}

TEST_F(World, MonstersChaseFightAndDie)
{
	auto a = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(a->inWorld);
	ASSERT_TRUE(walkTo(*a, {20, 15, 7})) << a->world.center.str(); // dirt road, outside the protection zone
	Player* p = game->getPlayerByName("Knight");
	ASSERT_NE(p, nullptr);
	EXPECT_EQ(a->world.stats.level, 1);
	EXPECT_EQ(a->world.stats.maxHealth, 100u);

	// a wolf spawned behind the house wall finds a path around it and attacks
	Monster* wolf = game->createMonster("Wolf", {26, 12, 7});
	ASSERT_NE(wolf, nullptr);
	const uint32_t wolfId = wolf->id();
	ASSERT_TRUE(pump([&] { return a->world.creatures().count(wolfId) == 1; }));
	EXPECT_EQ(a->world.creatures().at(wolfId).info.type, CreatureType::Monster);
	ASSERT_TRUE(pump(
	    [&] {
		    Creature* w = game->getCreature(wolfId);
		    return w && w->pos.isAdjacent(p->pos);
	    },
	    10000ms));
	ASSERT_TRUE(pump([&] { return a->world.stats.health < 100 || a->count(ServerOp::MagicEffect) > 3; }, 10000ms));
	game->removeCreature(wolfId);
	ASSERT_TRUE(pump([&] { return a->world.creatures().count(wolfId) == 0; }));

	// the player kills a rat: target confirmation, damage text, health bar updates, experience, corpse
	Monster* rat = game->createMonster("Rat", {21, 15, 7});
	ASSERT_NE(rat, nullptr);
	const uint32_t ratId = rat->id();
	const Position ratPos = rat->pos;
	ASSERT_TRUE(pump([&] { return a->world.creatures().count(ratId) == 1; }));
	{
		auto w = message(ClientOp::Attack);
		w.add<uint32_t>(ratId);
		a->send(std::move(w));
	}
	ASSERT_TRUE(pump([&] { return game->getCreature(ratId) == nullptr; }, 30000ms));
	ASSERT_TRUE(pump([&] { return a->world.creatures().count(ratId) == 0 && a->world.attackTarget == 0; }));
	EXPECT_GE(a->count(ServerOp::AttackTarget), 2u); // confirmed, then cleared on death
	EXPECT_GE(a->count(ServerOp::AnimatedText), 1u);
	EXPECT_GE(a->count(ServerOp::CreatureHealth), 1u);
	ASSERT_TRUE(pump([&] { return a->world.stats.experience >= 8; }));
	EXPECT_EQ(p->experience, 8u);
	const Tile* corpseTile = game->map().getTile(ratPos); // the rat may have moved: search near it
	bool corpse = corpseTile && std::any_of(corpseTile->items().begin(), corpseTile->items().end(),
	                                        [](auto& it) { return it.typeId == 90; });
	game->map().forEachTile([&](const Tile& t) {
		for (auto& it : t.items()) {
			if (it.typeId == 90) {
				corpse = true;
			}
		}
	});
	EXPECT_TRUE(corpse);

	// attacking from the protection zone or attacking NPCs is refused
	{
		auto npcs = game->npcIds();
		ASSERT_FALSE(npcs.empty());
		game->playerAttack(p->id(), npcs.front());
		EXPECT_EQ(p->attackTarget, 0u);
	}

	// death: back to the temple with full health, losing 10% experience
	Monster* killer = game->createMonster("Skeleton", {22, 15, 7});
	ASSERT_NE(killer, nullptr);
	p->experience = 1000;
	game->changeHealth(*p, killer, -10000);
	EXPECT_EQ(p->pos, game->map().spawn);
	EXPECT_EQ(p->health, p->maxHealth);
	EXPECT_EQ(p->experience, 900u);
	EXPECT_EQ(p->level, 4); // 900 exp: level 4 (600..999)
	ASSERT_TRUE(pump([&] { return a->world.center == game->map().spawn && a->world.stats.experience == 900; }));
	EXPECT_EQ(game->scripts().errorCount(), 0u);
}

// Inventory: starter items, split / merge between slots, drop on the ground, pick up, use a potion.
TEST_F(World, InventoryDragDropAndUse)
{
	auto a = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(a->inWorld);
	ASSERT_TRUE(pump([&] { return a->world.inventoryVersion > 0; }));
	auto slotOf = [&](uint16_t id) -> int {
		for (size_t slot = 0; slot < a->world.inventory.slotCount(); ++slot) {
			if (a->world.inventory.slot(slot) && a->world.inventory.slot(slot)->typeId == id) {
				return int(slot);
			}
		}
		return -1;
	};
	const int coins = slotOf(64);
	ASSERT_GE(coins, 0);
	EXPECT_EQ(a->world.inventory.slot(coins)->count, 50);
	auto move = [&](const ItemLocation& from, const ItemLocation& to, uint16_t count) {
		const uint64_t version = a->world.inventoryVersion;
		const size_t tileUpdates = a->count(ServerOp::TileUpdate);
		auto w = message(ClientOp::MoveItem);
		writeItemLocation(w, from);
		writeItemLocation(w, to);
		w.add<uint16_t>(count);
		a->send(std::move(w));
		return pump(
		    [&] { return a->world.inventoryVersion != version || a->count(ServerOp::TileUpdate) != tileUpdates; });
	};
	const uint8_t freeSlot = 19;
	ASSERT_TRUE(move(ItemLocation::inventory(uint8_t(coins)), ItemLocation::inventory(freeSlot), 20)); // split
	ASSERT_TRUE(pump([&] { return a->world.inventory.slot(freeSlot) && a->world.inventory.slot(coins)->count == 30; }));
	ASSERT_TRUE(move(ItemLocation::inventory(freeSlot), ItemLocation::inventory(uint8_t(coins)), 0)); // merge back
	ASSERT_TRUE(
	    pump([&] { return !a->world.inventory.slot(freeSlot) && a->world.inventory.slot(coins)->count == 50; }));

	// drop 10 coins on the own tile, then pick them up into the free slot
	const Position here = a->world.center;
	ASSERT_TRUE(move(ItemLocation::inventory(uint8_t(coins)), ItemLocation::world(here), 10));
	ASSERT_TRUE(pump([&] {
		const NetTile* tile = a->world.tile(here);
		return tile && !tile->items.empty() && tile->items.back().id == 64 && tile->items.back().count == 10;
	}));
	EXPECT_EQ(game->map().getTile(here)->items().back().count, 10);
	ASSERT_TRUE(move(ItemLocation::world(here, 64), ItemLocation::inventory(freeSlot), 0));
	ASSERT_TRUE(
	    pump([&] { return a->world.inventory.slot(freeSlot) && a->world.inventory.slot(freeSlot)->count == 10; }));
	EXPECT_NE(game->map().getTile(here)->items().back().typeId, 64);

	// a potion heals and is consumed
	const int potions = slotOf(66);
	ASSERT_GE(potions, 0);
	Player* p = game->getPlayerByName("Knight");
	ASSERT_NE(p, nullptr);
	game->changeHealth(*p, nullptr, -60);
	const int damaged = p->health;
	auto use = message(ClientOp::UseInventoryItem);
	writeItemLocation(use, ItemLocation::inventory(uint8_t(potions)));
	a->send(std::move(use));
	ASSERT_TRUE(pump([&] { return a->world.inventory.slot(potions) && a->world.inventory.slot(potions)->count == 2; }));
	EXPECT_GT(p->health, damaged);

	// the inventory is saved with the character
	game->savePlayer(*p);
	{
		sol::state lua;
		const sol::table save = lua.script_file((playersDir / "Knight.lua").string());
		EXPECT_EQ(save.get<sol::table>("inventory").size(), 4u); // coins, 10 coins, potions, sword
	}
	const int64_t logins = p->storage.at("logins");

	// after logging in again the saved inventory and storage come back (and no new starter items)
	a.reset();
	ASSERT_TRUE(pump([&] { return game->getPlayerByName("Knight") == nullptr; }));
	auto again = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(again->inWorld);
	ASSERT_TRUE(pump([&] { return again->world.inventoryVersion > 0; }));
	size_t stacks = 0;
	for (size_t slot = 0; slot < again->world.inventory.slotCount(); ++slot) {
		stacks += again->world.inventory.slot(slot) ? 1 : 0;
	}
	EXPECT_EQ(stacks, 4u);
	p = game->getPlayerByName("Knight");
	ASSERT_NE(p, nullptr);
	EXPECT_EQ(p->storage.at("logins"), logins + 1);
}

// Monsters and NPCs nobody can see do not think; a ranged monster shows its missile.
TEST_F(World, UnseenCreaturesSkipAiAndMissilesAreSent)
{
	auto a = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(a->inWorld);
	ASSERT_TRUE(walkTo(*a, {20, 15, 7})) << a->world.center.str();
	Player* p = game->getPlayerByName("Knight");
	ASSERT_NE(p, nullptr);

	Monster* unseenWolf = game->createMonster("Wolf", {53, 16, 7}); // in the forest, far out of sight
	ASSERT_NE(unseenWolf, nullptr);
	const uint32_t unseenWolfId = unseenWolf->id();
	const Position unseenWolfStart = unseenWolf->pos;
	io.run_for(1500ms);
	unseenWolf = static_cast<Monster*>(game->getCreature(unseenWolfId));
	ASSERT_NE(unseenWolf, nullptr);
	EXPECT_EQ(unseenWolf->pos, unseenWolfStart);
	EXPECT_EQ(unseenWolf->nextThinkAt, Creature::Clock::time_point{}); // never ran its AI
	game->removeCreature(unseenWolfId);

	Monster* spider = game->createMonster("Cave Spider", {23, 15, 7});
	ASSERT_NE(spider, nullptr);
	const uint32_t spiderId = spider->id();
	ASSERT_TRUE(pump([&] { return a->count(ServerOp::DistanceEffect) > 0; }, 15000ms));
	ASSERT_FALSE(a->world.missiles.empty());
	EXPECT_EQ(a->world.missiles.back().type, game->assets().missileId("energy-bolt").value());
	EXPECT_EQ(a->world.missiles.back().to, p->pos);
	game->removeCreature(spiderId);
}

// Wearing an item moves it into the equipment slot and adds its Lua attributes to the player's stats; taking it
// off removes them again. Items that do not fit the slot are refused.
TEST_F(World, EquipmentChangesStats)
{
	auto a = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(a->inWorld);
	ASSERT_TRUE(pump([&] { return a->world.inventoryVersion > 0 && a->world.stats.maxHealth > 0; }));
	Player* p = game->getPlayerByName("Knight");
	ASSERT_NE(p, nullptr);
	const ItemType* sword = game->items().findByName("short sword");
	const ItemType* ring = game->items().findByName("ring of vitality");
	ASSERT_NE(sword, nullptr);
	ASSERT_NE(ring, nullptr);
	ASSERT_TRUE(sword->attributes.slot.has_value()); // set by Lua/items/equipment.lua
	EXPECT_EQ(*sword->attributes.slot, EquipSlot::Weapon);
	ASSERT_GT(sword->attributes.attack, 0);

	int swordSlot = -1;
	for (size_t slot = 0; slot < p->inventory.slotCount(); ++slot) {
		if (p->inventory.slot(slot) && p->inventory.slot(slot)->typeId == sword->id) {
			swordSlot = int(slot);
		}
	}
	ASSERT_GE(swordSlot, 0);
	auto moveItem = [&](const ItemLocation& from, const ItemLocation& to) {
		auto w = message(ClientOp::MoveItem);
		writeItemLocation(w, from);
		writeItemLocation(w, to);
		w.add<uint16_t>(0);
		a->send(std::move(w));
	};

	// the wrong slot is refused
	moveItem(ItemLocation::inventory(uint8_t(swordSlot)), ItemLocation::equipment(EquipSlot::Head));
	io.run_for(200ms);
	EXPECT_FALSE(p->equipment.slot(EquipSlot::Head).has_value());

	// the weapon slot takes it, the attack goes up on the server and the client
	moveItem(ItemLocation::inventory(uint8_t(swordSlot)), ItemLocation::equipment(EquipSlot::Weapon));
	ASSERT_TRUE(pump([&] { return a->world.equipment.slot(EquipSlot::Weapon).has_value(); }));
	EXPECT_FALSE(p->inventory.slot(swordSlot).has_value());
	EXPECT_EQ(p->bonus.attack, sword->attributes.attack);
	ASSERT_TRUE(pump([&] { return a->world.stats.attack == sword->attributes.attack; }));

	// a ring adds max health
	const uint32_t healthBefore = p->maxHealth;
	ASSERT_EQ(game->giveItem(*p, Item(ring->id, 1)), 1);
	int ringSlot = -1;
	for (size_t slot = 0; slot < p->inventory.slotCount(); ++slot) {
		if (p->inventory.slot(slot) && p->inventory.slot(slot)->typeId == ring->id) {
			ringSlot = int(slot);
		}
	}
	ASSERT_GE(ringSlot, 0);
	game->addExperience(*p, 1000); // the ring needs level 2 (Lua/events/equipment.lua)
	auto use = message(ClientOp::UseInventoryItem);
	writeItemLocation(use, ItemLocation::inventory(uint8_t(ringSlot))); // using wearable items puts them on
	a->send(std::move(use));
	ASSERT_TRUE(pump([&] { return p->equipment.slot(EquipSlot::Ring).has_value(); }));
	EXPECT_GT(p->maxHealth, healthBefore);

	// taking the sword off (into any free inventory slot) removes its attack; worn items are saved
	auto takeOff = message(ClientOp::UseInventoryItem);
	writeItemLocation(takeOff, ItemLocation::equipment(EquipSlot::Weapon));
	a->send(std::move(takeOff));
	ASSERT_TRUE(pump([&] { return !p->equipment.slot(EquipSlot::Weapon).has_value(); }));
	EXPECT_EQ(p->bonus.attack, 0);
	game->savePlayer(*p);
	sol::state lua;
	const sol::table save = lua.script_file((playersDir / "Knight.lua").string());
	EXPECT_EQ(save["equipment"]["ring"]["id"].get<int>(), int(ring->id));
}
