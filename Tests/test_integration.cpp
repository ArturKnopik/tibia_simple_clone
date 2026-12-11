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
#include <sstream>
#include <sol/sol.hpp>

using namespace g2d;
namespace asio = boost::asio;
using namespace std::chrono_literals;

namespace {

struct TestClient
{
	asio::io_context& io;
	std::shared_ptr<Connection> connection;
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
		if (connection) {
			connection->close("test client destroyed");
		}
	}

	void connect(uint16_t port)
	{
		asio::ip::tcp::socket socket(io);
		socket.connect({asio::ip::make_address("127.0.0.1"), port});
		connection = std::make_shared<Connection>(std::move(socket));
		connection->start(
		    [this, alive = alive](std::vector<uint8_t>&& messageBytes) {
			    if (*alive) {
				    onMessage(messageBytes);
			    }
		    },
		    [this, alive = alive](const std::string&) {
			    if (*alive) {
				    closed = true;
			    }
		    });
	}
	void send(NetworkMessage&& outgoingMessage) { connection->send(std::move(outgoingMessage.data())); }
	void login(const std::string& name, const std::string& password)
	{
		auto outgoingMessage = message(ClientOp::LoginRequest);
		outgoingMessage.add<uint16_t>(PROTOCOL_VERSION);
		outgoingMessage.addString(name);
		outgoingMessage.addString(password);
		send(std::move(outgoingMessage));
	}
	void onMessage(std::vector<uint8_t>& messageBytes)
	{
		NetworkMessage incomingMessage(messageBytes);
		const auto operation = static_cast<ServerOp>(incomingMessage.getOpcode());
		ops.push_back(operation);
		switch (operation) {
			case ServerOp::LoginResponse:
				if (incomingMessage.getByte()) {
					loginOk = true;
					incomingMessage.getString();
					character = incomingMessage.getString();
				} else {
					loginFailed = true;
					lastError = incomingMessage.getString();
				}
				return;
			case ServerOp::CharacterData:
				return;
			case ServerOp::EnterWorldResponse:
				if (incomingMessage.getByte()) {
					incomingMessage.getString();
					world.selfId = incomingMessage.get<uint32_t>();
					world.mapId = incomingMessage.getString();
					world.mapName = incomingMessage.getString();
					inWorld = true;
				} else {
					lastError = incomingMessage.getString();
				}
				return;
			case ServerOp::Pong:
			case ServerOp::Disconnect:
				return;
			case ServerOp::MapSlice:
				lastSliceBytes = messageBytes.size();
				break;
			case ServerOp::MapDescription:
			case ServerOp::FloorChange:
				lastFullMapBytes = messageBytes.size();
				break;
			default:
				break;
		}
		ASSERT_TRUE(world.handle(operation, incomingMessage)) << "unhandled opcode " << int(operation);
	}
	size_t count(ServerOp operation) const { return std::count(ops.begin(), ops.end(), operation); }
};

class World : public ::testing::Test
{
protected:
	void SetUp() override
	{
		config.root = findDataRoot();
		config.port = 0;
		config.playerStepMilliseconds = 60;
		config.spawnMonsters = false;                       // tests create the monsters they need
		config.starterItems = {{64, 50}, {66, 3}, {67, 1}}; // coins, potions, sword
		playersDirectory = std::filesystem::temp_directory_path() / "g2d_test_players";
		std::filesystem::remove_all(playersDirectory);
		config.playersDirectory = playersDirectory.string();
		// own accounts, independent of Data/accounts.txt (which is meant to be edited by hand)
		auto result = accounts.parse(
		    "test@example.com|TestPassword123|Knight|0\n"
		    "player2@example.com|AnotherPassword456|Mage|1\n"
		    "player3@example.com|ThirdPassword789|Ranger|3\n");
		ASSERT_TRUE(result.ok) << result.error;
		ASSERT_TRUE(result.warnings.empty());
		game = std::make_unique<Game>(io, config);
		std::string error;
		ASSERT_TRUE(game->init(error)) << error;
		ASSERT_EQ(game->scripts().errorCount(), 0u);
		server = std::make_unique<Server>(io, *game, accounts, config);
		ASSERT_TRUE(server->listen(error)) << error;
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
		std::filesystem::remove_all(playersDirectory);
	}

	template <class P>
	bool pump(P predicate, std::chrono::milliseconds timeout = 5000ms)
	{
		const auto end = std::chrono::steady_clock::now() + timeout;
		while (!predicate()) {
			if (std::chrono::steady_clock::now() > end) {
				return false;
			}
			io.run_for(5ms);
		}
		return true;
	}

	std::unique_ptr<TestClient> enter(const std::string& name, const std::string& password)
	{
		auto client = std::make_unique<TestClient>(io, game->items(), game->assets());
		client->connect(server->port());
		client->login(name, password);
		EXPECT_TRUE(pump([&] { return client->loginOk || client->loginFailed; }));
		if (!client->loginOk) {
			return client;
		}
		client->send(message(ClientOp::EnterWorldRequest));
		EXPECT_TRUE(pump([&] { return client->inWorld && client->world.hasMap; }));
		return client;
	}

	// One validated step through the server. Returns true if the server moved us.
	bool step(TestClient& client, Direction direction)
	{
		const Position before = client.world.center;
		const size_t cancels = client.count(ServerOp::CancelWalk);
		auto outgoingMessage = message(ClientOp::Walk);
		outgoingMessage.addByte(uint8_t(direction));
		client.send(std::move(outgoingMessage));
		pump([&] { return client.world.center != before || client.count(ServerOp::CancelWalk) > cancels; }, 3000ms);
		io.run_for(10ms);
		return client.world.center != before;
	}

	// BFS over the authoritative map, walking step by step; avoids triggering transitions on the way.
	bool walkTo(TestClient& client, const Position& target)
	{
		for (int attempt = 0; attempt < 200; ++attempt) {
			const Position current = client.world.center;
			if (current == target) {
				return true;
			}
			Map* map = &game->map();
			if (current.z != target.z) {
				return false;
			}
			std::unordered_map<Position, Position, PositionHash> previous;
			std::deque<Position> queue{current};
			previous[current] = current;
			bool found = false;
			while (!queue.empty() && !found) {
				Position position = queue.front();
				queue.pop_front();
				for (int directionIndex = 0; directionIndex < 4; ++directionIndex) {
					Position neighbour = position.moved(Direction(directionIndex));
					if (neighbour == position || previous.count(neighbour) || !Map::isValidPosition(neighbour)) {
						continue;
					}
					const Tile* tile = map->getTile(neighbour);
					if (!tile || !tile->isWalkable(game->items())) {
						continue;
					}
					if (neighbour != target && (tile->transitionItem() || tile->hasCreatures())) {
						continue;
					}
					previous[neighbour] = position;
					if (neighbour == target) {
						found = true;
						break;
					}
					queue.push_back(neighbour);
				}
			}
			if (!found) {
				return false;
			}
			Position nextStep = target;
			while (previous[nextStep] != current) {
				nextStep = previous[nextStep];
			}
			step(client, directionTo(current, nextStep));
			if (client.world.center.z != current.z) {
				return client.world.center == target || true;
			}
		}
		return client.world.center == target;
	}

	asio::io_context io;
	ServerConfig config;
	AccountStore accounts;
	std::unique_ptr<Game> game;
	std::unique_ptr<Server> server;
	std::filesystem::path playersDirectory;
};

} // namespace

TEST_F(World, LoginRejectsBadCredentialsAndDuplicates)
{
	auto bad = enter("test@example.com", "WrongPassword");
	EXPECT_TRUE(bad->loginFailed);
	EXPECT_EQ(bad->lastError, "Invalid login or password.");
	auto bad2 = enter("nobody@example.com", "TestPassword123");
	EXPECT_EQ(bad2->lastError, "Invalid login or password."); // same message: does not reveal which part was wrong

	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	EXPECT_EQ(client->character, "Knight");
	auto dup = enter("TEST@example.com", "TestPassword123");
	EXPECT_TRUE(dup->loginFailed);
	EXPECT_EQ(dup->lastError, "This account is already logged in.");
}

TEST_F(World, FullScenario)
{
	auto firstClient = enter("test@example.com", "TestPassword123");
	auto secondClient = enter("player2@example.com", "AnotherPassword456");
	ASSERT_TRUE(firstClient->inWorld && secondClient->inWorld);
	EXPECT_EQ(firstClient->world.mapId, "world");
	const size_t fullBytes = firstClient->lastFullMapBytes;
	EXPECT_GT(fullBytes, 500u);

	// each player sees the other
	ASSERT_TRUE(pump([&] {
		return firstClient->world.creatures().count(secondClient->world.selfId) &&
		       secondClient->world.creatures().count(firstClient->world.selfId);
	}));

	// walking: only slices are sent, much smaller than the full description
	const Position start = firstClient->world.center;
	const size_t fullMaps = firstClient->count(ServerOp::MapDescription);
	ASSERT_TRUE(walkTo(*firstClient, {14, 13, 7})) << firstClient->world.center.str();
	EXPECT_GT(firstClient->world.slicesReceived, 0u);
	EXPECT_EQ(firstClient->count(ServerOp::MapDescription), fullMaps);
	EXPECT_LT(firstClient->lastSliceBytes, fullBytes / 4);
	for (auto& [position, tile] : firstClient->world.tiles()) {
		EXPECT_TRUE(canSee(firstClient->world.center, position));
	}
	(void)start;

	// B sees A's movement
	ASSERT_TRUE(pump([&] {
		auto& creatures = secondClient->world.creatures();
		auto found = creatures.find(firstClient->world.selfId);
		return found != creatures.end() && found->second.position == firstClient->world.center;
	}));

	// collision: the house wall at (12,10)
	ASSERT_TRUE(walkTo(*firstClient, {12, 11, 7}));
	EXPECT_FALSE(step(*firstClient, Direction::North));
	EXPECT_EQ(firstClient->world.center, (Position{12, 11, 7}));
	EXPECT_GE(firstClient->count(ServerOp::CancelWalk), 1u);

	// stairs up into the tower (31,6,7) -> floor 6: a walk, not a teleport
	const size_t effectsBefore = firstClient->count(ServerOp::MagicEffect);
	ASSERT_TRUE(walkTo(*firstClient, {31, 6, 7}));
	ASSERT_TRUE(pump([&] { return firstClient->world.center.z == 6; })) << firstClient->world.center.str();
	EXPECT_EQ(firstClient->world.center, (Position{32, 6, 6}));
	EXPECT_GE(firstClient->count(ServerOp::FloorChange), 1u);
	EXPECT_EQ(firstClient->count(ServerOp::MagicEffect), effectsBefore); // no teleport/puff effects
	{
		const auto* self = firstClient->world.self();
		ASSERT_NE(self, nullptr);
		EXPECT_EQ(self->from, (Position{31, 6, 7})); // the client animates the step across floors
		EXPECT_GT(self->walkMilliseconds, 0);
	}
	// stairs down (32,7,6) -> back to floor 7, in front of the stairs up
	ASSERT_TRUE(walkTo(*firstClient, {32, 7, 6}));
	ASSERT_TRUE(pump([&] { return firstClient->world.center.z == 7; }));
	EXPECT_EQ(firstClient->world.center, (Position{31, 7, 7}));

	// hole into the cave and ladder back up (ladder is "used", not stepped)
	ASSERT_TRUE(walkTo(*firstClient, {14, 21, 7}));
	ASSERT_TRUE(pump([&] { return firstClient->world.center.z == 8; }));
	EXPECT_EQ(firstClient->world.center, (Position{13, 20, 8}));
	for (auto& [position, tile] : firstClient->world.tiles()) {
		EXPECT_GE(position.z, 6); // underground view: floors z-2..z+2
	}
	ASSERT_TRUE(walkTo(*firstClient, {15, 21, 8}));
	{
		auto outgoingMessage = message(ClientOp::Use);
		outgoingMessage.addPosition({15, 21, 8});
		firstClient->send(std::move(outgoingMessage));
	}
	ASSERT_TRUE(pump([&] { return firstClient->world.center.z == 7; }));
	EXPECT_EQ(firstClient->world.center, (Position{15, 22, 7}));
	{
		const auto* self = firstClient->world.self();
		ASSERT_NE(self, nullptr);
		EXPECT_EQ(self->walkMilliseconds, 0); // the ladder lands on other x/y: moved at once, no walk animation
	}

	// one world map: the road east of town leads straight into the forest, streamed in slices only
	const size_t descriptionsBefore = firstClient->count(ServerOp::MapDescription);
	ASSERT_TRUE(walkTo(*firstClient, {52, 16, 7})) << firstClient->world.center.str();
	EXPECT_EQ(firstClient->count(ServerOp::MapDescription), descriptionsBefore);
	EXPECT_EQ(firstClient->world.mapId, "world");
	EXPECT_EQ(firstClient->world.creatures().count(secondClient->world.selfId), 0u);
	ASSERT_TRUE(pump(
	    [&] { return secondClient->world.creatures().count(firstClient->world.selfId) == 0; })); // B lost sight of A
	// out of sight, but both still know each other: coming back sends only the id
	EXPECT_EQ(firstClient->world.knownCreatures().count(secondClient->world.selfId), 1u);
	EXPECT_EQ(secondClient->world.knownCreatures().count(firstClient->world.selfId), 1u);
	{
		Player* knight = game->getPlayerByName("Knight");
		ASSERT_NE(knight, nullptr);
		EXPECT_TRUE(knight->knownCreatures.contains(secondClient->world.selfId));
		EXPECT_TRUE(knight->knownCreatures.contains(firstClient->world.selfId));
	}
	ASSERT_TRUE(walkTo(*firstClient, {38, 14, 7})) << firstClient->world.center.str();
	EXPECT_EQ(firstClient->count(ServerOp::MapDescription), descriptionsBefore);

	// Lua reacted to world events
	Player* knight = game->getPlayerByName("Knight");
	ASSERT_NE(knight, nullptr);
	EXPECT_EQ(knight->storage[1], 1);
	EXPECT_GT(knight->storage[3], 20);
	EXPECT_EQ(game->scripts().errorCount(), 0u);
	EXPECT_EQ(game->npcIds().size(), 2u);

	// B walks next to A and both still see each other after the round trip
	ASSERT_TRUE(walkTo(*secondClient, {36, 14, 7}));
	ASSERT_TRUE(pump([&] { return firstClient->world.creatures().count(secondClient->world.selfId) == 1; }));

	// chat + Lua command
	{
		auto outgoingMessage = message(ClientOp::Say);
		outgoingMessage.addString("!steps");
		firstClient->send(std::move(outgoingMessage));
	}
	ASSERT_TRUE(pump([&] {
		for (auto& line : firstClient->world.chat) {
			if (line.text.find("You walked") == 0) {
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
	auto client = std::make_unique<TestClient>(io, game->items(), game->assets());
	client->connect(server->port());
	auto outgoingMessage = message(ClientOp::Walk); // walk before login
	outgoingMessage.addByte(0);
	client->send(std::move(outgoingMessage));
	EXPECT_TRUE(pump([&] { return client->closed; }));
}

TEST_F(World, MonstersChaseFightAndDie)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str(); // dirt road, outside the protection zone
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	EXPECT_EQ(client->world.stats.level, 1);
	EXPECT_EQ(client->world.stats.maxHealth, 100u);

	// a wolf spawned behind the house wall finds a path around it and attacks
	Monster* wolf = game->createMonster("Wolf", {26, 12, 7});
	ASSERT_NE(wolf, nullptr);
	const uint32_t wolfId = wolf->id();
	ASSERT_TRUE(pump([&] { return client->world.creatures().count(wolfId) == 1; }));
	EXPECT_EQ(client->world.creatures().at(wolfId).info.type, CreatureType::Monster);
	ASSERT_TRUE(pump(
	    [&] {
		    Creature* wolf = game->getCreature(wolfId);
		    return wolf && wolf->position.isAdjacent(player->position);
	    },
	    10000ms));
	ASSERT_TRUE(
	    pump([&] { return client->world.stats.health < 100 || client->count(ServerOp::MagicEffect) > 3; }, 10000ms));
	game->removeCreature(wolfId);
	ASSERT_TRUE(pump([&] { return client->world.creatures().count(wolfId) == 0; }));

	// the player kills a rat: target confirmation, damage text, health bar updates, experience, corpse
	Monster* rat = game->createMonster("Rat", {21, 15, 7});
	ASSERT_NE(rat, nullptr);
	const uint32_t ratId = rat->id();
	const Position ratPosition = rat->position;
	ASSERT_TRUE(pump([&] { return client->world.creatures().count(ratId) == 1; }));
	EXPECT_EQ(client->world.knownCreatures().count(ratId), 1u);
	{
		// a creature the client was never sent cannot be attacked
		Monster* unseen = game->createMonster("Rat", {53, 16, 7}); // in the forest, far out of sight
		ASSERT_NE(unseen, nullptr);
		EXPECT_FALSE(player->knownCreatures.contains(unseen->id()));
		auto attackMessage = message(ClientOp::Attack);
		attackMessage.add<uint32_t>(unseen->id());
		client->send(std::move(attackMessage));
		ASSERT_TRUE(pump([&] {
			return std::any_of(client->world.chat.begin(), client->world.chat.end(),
			                   [](auto& line) { return line.text == "Target not found."; });
		}));
		EXPECT_EQ(player->attackTarget, 0u);
		game->removeCreature(unseen->id());
	}
	const uint64_t experienceBeforeRat = player->experience;
	{
		auto outgoingMessage = message(ClientOp::Attack);
		outgoingMessage.add<uint32_t>(ratId);
		client->send(std::move(outgoingMessage));
	}
	ASSERT_TRUE(pump([&] { return game->getCreature(ratId) == nullptr; }, 30000ms));
	ASSERT_TRUE(pump([&] { return client->world.creatures().count(ratId) == 0 && client->world.attackTarget == 0; }));
	EXPECT_GE(client->count(ServerOp::AttackTarget), 2u); // confirmed, then cleared on death
	EXPECT_GE(client->count(ServerOp::AnimatedText), 1u);
	EXPECT_GE(client->count(ServerOp::CreatureHealth), 1u);
	ASSERT_TRUE(pump([&] { return client->world.stats.experience >= experienceBeforeRat + 8; }));
	EXPECT_EQ(player->experience, experienceBeforeRat + 8);
	const Tile* corpseTile = game->map().getTile(ratPosition); // the rat may have moved: search near it
	bool corpse = corpseTile && std::any_of(corpseTile->items().begin(), corpseTile->items().end(),
	                                        [](auto& item) { return item.typeId == 90; });
	game->map().forEachTile([&](const Tile& tile) {
		for (auto& item : tile.items()) {
			if (item.typeId == 90) {
				corpse = true;
			}
		}
	});
	EXPECT_TRUE(corpse);

	// attacking from the protection zone or attacking NPCs is refused
	{
		auto npcs = game->npcIds();
		ASSERT_FALSE(npcs.empty());
		game->playerAttack(player->id(), npcs.front());
		EXPECT_EQ(player->attackTarget, 0u);
	}

	// death: back to the temple with full health, losing 10% experience
	Monster* killer = game->createMonster("Skeleton", {22, 15, 7});
	ASSERT_NE(killer, nullptr);
	player->experience = 1000;
	game->changeHealth(*player, killer, -10000);
	EXPECT_EQ(player->position, game->map().spawn);
	EXPECT_EQ(player->health, player->maxHealth);
	EXPECT_EQ(player->experience, 900u);
	EXPECT_EQ(player->level, 4); // 900 exp: level 4 (600..999)
	ASSERT_TRUE(
	    pump([&] { return client->world.center == game->map().spawn && client->world.stats.experience == 900; }));
	EXPECT_EQ(game->scripts().errorCount(), 0u);
}

// Inventory: starter items, split / merge between slots, drop on the ground, pick up, use a potion.
TEST_F(World, InventoryDragDropAndUse)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(pump([&] { return client->world.inventoryVersion > 0; }));
	auto slotOf = [&](uint16_t id) -> int {
		for (size_t slot = 0; slot < client->world.inventory.slotCount(); ++slot) {
			if (client->world.inventory.slot(slot) && client->world.inventory.slot(slot)->typeId == id) {
				return int(slot);
			}
		}
		return -1;
	};
	const int coins = slotOf(64);
	ASSERT_GE(coins, 0);
	EXPECT_EQ(client->world.inventory.slot(coins)->count, 50);
	auto move = [&](const ItemLocation& from, const ItemLocation& to, uint16_t count) {
		const uint64_t version = client->world.inventoryVersion;
		const size_t tileUpdates = client->count(ServerOp::TileUpdate);
		auto outgoingMessage = message(ClientOp::MoveItem);
		writeItemLocation(outgoingMessage, from);
		writeItemLocation(outgoingMessage, to);
		outgoingMessage.add<uint16_t>(count);
		client->send(std::move(outgoingMessage));
		return pump([&] {
			return client->world.inventoryVersion != version || client->count(ServerOp::TileUpdate) != tileUpdates;
		});
	};
	const uint8_t freeSlot = 19;
	ASSERT_TRUE(move(ItemLocation::inventory(uint8_t(coins)), ItemLocation::inventory(freeSlot), 20)); // split
	ASSERT_TRUE(pump(
	    [&] { return client->world.inventory.slot(freeSlot) && client->world.inventory.slot(coins)->count == 30; }));
	ASSERT_TRUE(move(ItemLocation::inventory(freeSlot), ItemLocation::inventory(uint8_t(coins)), 0)); // merge back
	ASSERT_TRUE(pump(
	    [&] { return !client->world.inventory.slot(freeSlot) && client->world.inventory.slot(coins)->count == 50; }));

	// drop 10 coins on the own tile, then pick them up into the free slot
	const Position here = client->world.center;
	ASSERT_TRUE(move(ItemLocation::inventory(uint8_t(coins)), ItemLocation::world(here), 10));
	ASSERT_TRUE(pump([&] {
		const NetTile* tile = client->world.tile(here);
		return tile && !tile->items.empty() && tile->items.back().id == 64 && tile->items.back().count == 10;
	}));
	EXPECT_EQ(game->map().getTile(here)->items().back().count, 10);
	ASSERT_TRUE(move(ItemLocation::world(here, 64), ItemLocation::inventory(freeSlot), 0));
	ASSERT_TRUE(pump(
	    [&] { return client->world.inventory.slot(freeSlot) && client->world.inventory.slot(freeSlot)->count == 10; }));
	EXPECT_NE(game->map().getTile(here)->items().back().typeId, 64);

	// a potion heals and is consumed
	const int potions = slotOf(66);
	ASSERT_GE(potions, 0);
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	game->changeHealth(*player, nullptr, -60);
	const int damaged = player->health;
	auto use = message(ClientOp::UseInventoryItem);
	writeItemLocation(use, ItemLocation::inventory(uint8_t(potions)));
	client->send(std::move(use));
	ASSERT_TRUE(pump(
	    [&] { return client->world.inventory.slot(potions) && client->world.inventory.slot(potions)->count == 2; }));
	EXPECT_GT(player->health, damaged);

	// the inventory is saved with the character
	game->savePlayer(*player);
	{
		sol::state lua;
		const sol::table save = lua.script_file((playersDirectory / "Knight.lua").string());
		EXPECT_EQ(save.get<sol::table>("inventory").size(), 4u); // coins, 10 coins, potions, sword
	}
	const int64_t logins = player->storage.at(1);

	// after logging in again the saved inventory and storage come back (and no new starter items)
	client.reset();
	ASSERT_TRUE(pump([&] { return game->getPlayerByName("Knight") == nullptr; }));
	auto again = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(again->inWorld);
	ASSERT_TRUE(pump([&] { return again->world.inventoryVersion > 0; }));
	size_t stacks = 0;
	for (size_t slot = 0; slot < again->world.inventory.slotCount(); ++slot) {
		stacks += again->world.inventory.slot(slot) ? 1 : 0;
	}
	EXPECT_EQ(stacks, 4u);
	player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	EXPECT_EQ(player->storage.at(1), logins + 1);
}

// Monsters and NPCs nobody can see do not think; a ranged monster shows its missile.
TEST_F(World, UnseenCreaturesSkipAiAndMissilesAreSent)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str();
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);

	Monster* unseenWolf = game->createMonster("Wolf", {53, 16, 7}); // in the forest, far out of sight
	ASSERT_NE(unseenWolf, nullptr);
	const uint32_t unseenWolfId = unseenWolf->id();
	const Position unseenWolfStart = unseenWolf->position;
	io.run_for(1500ms);
	unseenWolf = static_cast<Monster*>(game->getCreature(unseenWolfId));
	ASSERT_NE(unseenWolf, nullptr);
	EXPECT_EQ(unseenWolf->position, unseenWolfStart);
	EXPECT_EQ(unseenWolf->nextThinkAt, Creature::Clock::time_point{}); // never ran its AI
	game->removeCreature(unseenWolfId);

	Monster* spider = game->createMonster("Cave Spider", {23, 15, 7});
	ASSERT_NE(spider, nullptr);
	const uint32_t spiderId = spider->id();
	ASSERT_TRUE(pump([&] { return client->count(ServerOp::DistanceEffect) > 0; }, 15000ms));
	ASSERT_FALSE(client->world.missiles.empty());
	EXPECT_EQ(client->world.missiles.back().type, game->assets().missileId("energy-bolt").value());
	EXPECT_EQ(client->world.missiles.back().to, player->position);
	game->removeCreature(spiderId);
}

// Wearing an item moves it into the equipment slot and adds its Lua attributes to the player's stats; taking it
// off removes them again. Items that do not fit the slot are refused.
TEST_F(World, EquipmentChangesStats)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(pump([&] { return client->world.inventoryVersion > 0 && client->world.stats.maxHealth > 0; }));
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	const ItemType* sword = game->items().findByName("short sword");
	const ItemType* ring = game->items().findByName("ring of vitality");
	ASSERT_NE(sword, nullptr);
	ASSERT_NE(ring, nullptr);
	ASSERT_TRUE(sword->attributes.slot.has_value()); // set by Lua/items/equipment.lua
	EXPECT_EQ(*sword->attributes.slot, EquipSlot::Weapon);
	ASSERT_GT(sword->attributes.attack, 0);

	int swordSlot = -1;
	for (size_t slot = 0; slot < player->inventory.slotCount(); ++slot) {
		if (player->inventory.slot(slot) && player->inventory.slot(slot)->typeId == sword->id) {
			swordSlot = int(slot);
		}
	}
	ASSERT_GE(swordSlot, 0);
	auto moveItem = [&](const ItemLocation& from, const ItemLocation& to) {
		auto outgoingMessage = message(ClientOp::MoveItem);
		writeItemLocation(outgoingMessage, from);
		writeItemLocation(outgoingMessage, to);
		outgoingMessage.add<uint16_t>(0);
		client->send(std::move(outgoingMessage));
	};

	// the wrong slot is refused
	moveItem(ItemLocation::inventory(uint8_t(swordSlot)), ItemLocation::equipment(EquipSlot::Head));
	io.run_for(200ms);
	EXPECT_FALSE(player->equipment.slot(EquipSlot::Head).has_value());

	// the weapon slot takes it, the attack goes up on the server and the client
	moveItem(ItemLocation::inventory(uint8_t(swordSlot)), ItemLocation::equipment(EquipSlot::Weapon));
	ASSERT_TRUE(pump([&] { return client->world.equipment.slot(EquipSlot::Weapon).has_value(); }));
	EXPECT_FALSE(player->inventory.slot(swordSlot).has_value());
	EXPECT_EQ(player->bonus.attack, sword->attributes.attack);
	ASSERT_TRUE(pump([&] { return client->world.stats.attack == sword->attributes.attack; }));

	// a ring adds max health
	const uint32_t healthBefore = player->maxHealth;
	ASSERT_EQ(game->giveItem(*player, Item(ring->id, 1)), 1);
	int ringSlot = -1;
	for (size_t slot = 0; slot < player->inventory.slotCount(); ++slot) {
		if (player->inventory.slot(slot) && player->inventory.slot(slot)->typeId == ring->id) {
			ringSlot = int(slot);
		}
	}
	ASSERT_GE(ringSlot, 0);
	game->addExperience(*player, 1000); // the ring needs level 2 (Lua/events/equipment.lua)
	auto use = message(ClientOp::UseInventoryItem);
	writeItemLocation(use, ItemLocation::inventory(uint8_t(ringSlot))); // using wearable items puts them on
	client->send(std::move(use));
	ASSERT_TRUE(pump([&] { return player->equipment.slot(EquipSlot::Ring).has_value(); }));
	EXPECT_GT(player->maxHealth, healthBefore);

	// taking the sword off (into any free inventory slot) removes its attack; worn items are saved
	auto takeOff = message(ClientOp::UseInventoryItem);
	writeItemLocation(takeOff, ItemLocation::equipment(EquipSlot::Weapon));
	client->send(std::move(takeOff));
	ASSERT_TRUE(pump([&] { return !player->equipment.slot(EquipSlot::Weapon).has_value(); }));
	EXPECT_EQ(player->bonus.attack, 0);
	game->savePlayer(*player);
	sol::state lua;
	const sol::table save = lua.script_file((playersDirectory / "Knight.lua").string());
	EXPECT_EQ(save["equipment"]["ring"]["id"].get<int>(), int(ring->id));
}

// A target that goes out of sight is lost (with a message); it stays known, so it comes back as its id.
TEST_F(World, AttackTargetLostOutOfSight)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str();
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	Monster* rat = game->createMonster("Rat", {23, 15, 7});
	ASSERT_NE(rat, nullptr);
	const uint32_t ratId = rat->id();
	ASSERT_TRUE(pump([&] { return client->world.creatures().count(ratId) == 1; }));
	{
		auto attackMessage = message(ClientOp::Attack);
		attackMessage.add<uint32_t>(ratId);
		client->send(std::move(attackMessage));
	}
	ASSERT_TRUE(pump([&] { return player->attackTarget == ratId; }));

	ASSERT_TRUE(game->teleportCreature(*player, {52, 16, 7})); // the forest, far out of sight
	EXPECT_EQ(player->attackTarget, 0u);
	ASSERT_TRUE(pump([&] {
		return client->world.attackTarget == 0 && client->world.creatures().count(ratId) == 0 &&
		       std::any_of(client->world.chat.begin(), client->world.chat.end(),
		                   [](auto& line) { return line.text == "Target lost."; });
	}));
	EXPECT_EQ(client->world.knownCreatures().count(ratId), 1u);
	EXPECT_TRUE(player->knownCreatures.contains(ratId));
	game->removeCreature(ratId);
}

// The player keeps swinging at a chosen target on the auto-attack timer, without another click.
TEST_F(World, PlayerAutoAttackRepeats)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str();
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	Monster* skeleton = game->createMonster("Skeleton", {21, 15, 7});
	ASSERT_NE(skeleton, nullptr);
	const uint32_t skeletonId = skeleton->id();
	ASSERT_TRUE(pump(
	    [&] {
		    Creature* creature = game->getCreature(skeletonId);
		    return creature && creature->position.isAdjacent(player->position);
	    },
	    10000ms));
	{
		auto attackMessage = message(ClientOp::Attack);
		attackMessage.add<uint32_t>(skeletonId);
		client->send(std::move(attackMessage));
	}
	ASSERT_TRUE(pump([&] { return player->attackTarget == skeletonId; }));
	const auto beforeFirst = player->nextAttackAt;
	ASSERT_TRUE(pump([&] { return player->nextAttackAt != beforeFirst; }, 5000ms)) << "no first swing";
	const auto afterFirst = player->nextAttackAt;
	ASSERT_TRUE(pump([&] { return player->nextAttackAt != afterFirst; }, 5000ms)) << "no second swing";
	game->removeCreature(skeletonId);
}

// Spells come from Lua (Lua/spells): saying the words spends mana, starts the cooldown and hits the target.
TEST_F(World, SpellSpendsManaAndRespectsCooldown)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str();
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	ASSERT_GT(player->maxMana, 0);
	EXPECT_EQ(player->mana, player->maxMana);
	ASSERT_TRUE(pump([&] { return client->world.stats.maxMana == uint32_t(player->maxMana); }));

	// the sample spells are loaded at startup and the lookup is case-insensitive
	const Spell* spell = game->scripts().findSpell("Exori Vis");
	ASSERT_NE(spell, nullptr);
	EXPECT_EQ(spell->mana, 10);
	EXPECT_EQ(spell->range, 4);
	// duplicate incantations are rejected (case-insensitively)
	std::string duplicateError;
	EXPECT_FALSE(game->scripts().runString("Spell('EXORI VIS'):register{level = 1}", duplicateError));
	EXPECT_FALSE(duplicateError.empty());
	EXPECT_NE(game->scripts().findSpell("exori vis"), nullptr);

	const auto say = [&](const std::string& text) {
		auto outgoingMessage = message(ClientOp::Say);
		outgoingMessage.addString(text);
		client->send(std::move(outgoingMessage));
	};
	Monster* rat = game->createMonster("Rat", {22, 15, 7});
	ASSERT_NE(rat, nullptr);
	const uint32_t ratId = rat->id();
	{
		auto attackMessage = message(ClientOp::Attack);
		attackMessage.add<uint32_t>(ratId);
		client->send(std::move(attackMessage));
	}
	ASSERT_TRUE(pump([&] { return player->attackTarget == ratId; }));

	const int manaBefore = player->mana;
	const size_t missiles = client->count(ServerOp::DistanceEffect);
	say("exori vis");
	ASSERT_TRUE(pump([&] { return player->mana == manaBefore - 10; })) << "the spell did not cost mana";
	EXPECT_TRUE(pump([&] { return client->count(ServerOp::DistanceEffect) > missiles; }));
	EXPECT_TRUE(pump([&] { return client->world.stats.mana == uint32_t(player->mana); }));

	// while the cooldown runs the same words cost nothing and a status message explains why
	const int manaAfterCast = player->mana;
	say("exori vis");
	ASSERT_TRUE(pump([&] {
		return std::any_of(client->world.chat.begin(), client->world.chat.end(), [](const auto& line) {
			return line.text == "You must wait before casting this spell again.";
		});
	}));
	EXPECT_EQ(player->mana, manaAfterCast);

	// mana regenerates once it was spent
	ASSERT_TRUE(pump([&] { return player->mana > manaAfterCast; }, 5000ms)) << "mana did not regenerate";

	// not enough mana: nothing is spent and the cooldown is not started
	std::string error;
	ASSERT_TRUE(game->scripts().runString("Spell('test costly'):register{level = 1, mana = 50, cooldown = 0}", error))
	    << error;
	player->mana = 5;
	say("test costly");
	ASSERT_TRUE(pump([&] {
		return std::any_of(client->world.chat.begin(), client->world.chat.end(),
		                   [](const auto& line) { return line.text == "Not enough mana."; });
	}));
	EXPECT_FALSE(player->spellCooldowns.contains("test costly"));
	EXPECT_LT(player->mana, 50);

	// the level requirement is checked before any mana is spent
	ASSERT_TRUE(game->scripts().runString("Spell('test legendary'):register{level = 50, mana = 0}", error)) << error;
	say("test legendary");
	ASSERT_TRUE(pump([&] {
		return std::any_of(client->world.chat.begin(), client->world.chat.end(),
		                   [](const auto& line) { return line.text == "You need level 50 to cast this spell."; });
	}));
	EXPECT_FALSE(player->spellCooldowns.contains("test legendary"));
	game->removeCreature(ratId);
}

// An AoE spell damages every monster standing on its area tiles; monsters outside the area are untouched.
TEST_F(World, AreaSpellHitsEveryMonsterInTheArea)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ASSERT_TRUE(walkTo(*client, {20, 15, 7})) << client->world.center.str();
	std::string error;
	ASSERT_TRUE(game->scripts().runString(
	    "Spell('test nova'):register{level = 1, mana = 0, cooldown = 0, "
	    "area = {{0,0},{1,0},{0,1},{-1,0},{0,-1}}, minDamage = 50, maxDamage = 50, effect = 'puff'}",
	    error))
	    << error;

	Monster* first = game->createMonster("Rat", {20, 14, 7});
	Monster* second = game->createMonster("Rat", {21, 15, 7});
	Monster* outside = game->createMonster("Rat", {23, 15, 7});
	ASSERT_NE(first, nullptr);
	ASSERT_NE(second, nullptr);
	ASSERT_NE(outside, nullptr);
	const uint32_t firstId = first->id(), secondId = second->id(), outsideId = outside->id();
	for (Monster* monster : {first, second, outside}) {
		monster->nextThinkAt = Creature::Clock::time_point::max(); // keep them on their tiles for the test
	}
	const size_t effects = client->count(ServerOp::MagicEffect);
	auto outgoingMessage = message(ClientOp::Say);
	outgoingMessage.addString("test nova");
	client->send(std::move(outgoingMessage));

	ASSERT_TRUE(pump([&] { return game->getCreature(firstId) == nullptr && game->getCreature(secondId) == nullptr; }));
	EXPECT_NE(game->getCreature(outsideId), nullptr);
	EXPECT_GE(client->count(ServerOp::MagicEffect), effects + 5);
	game->removeCreature(outsideId);
}

// Mana is part of the saved character and comes back on the next login.
TEST_F(World, ManaIsSavedAndLoaded)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	player->mana = 42;
	game->savePlayer(*player);
	{
		sol::state lua;
		const sol::table save = lua.script_file((playersDirectory / "Knight.lua").string());
		EXPECT_EQ(save.get<int>("mana"), 42);
	}

	client.reset();
	ASSERT_TRUE(pump([&] { return game->getPlayerByName("Knight") == nullptr; }));
	auto again = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(again->inWorld);
	player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	EXPECT_GE(player->mana, 42);
	EXPECT_LT(player->mana, player->maxMana);
	ASSERT_TRUE(pump([&] { return again->world.stats.mana >= 42u; }));
}

// Decay (ItemType::decayTime / decayTo) runs on the game dispatcher: the instance turns into its target keeping its
// attributes, the target decays on its own, and decayTo 0 removes the item. Uses the shipped chain
// dead goblin -> pile of bones -> gone (Data/items/corpses.json), only made faster.
TEST_F(World, ItemsOnTilesDecayIntoTheirTarget)
{
	ItemTypes& types = game->mutableItems();
	ASSERT_EQ(types.get(92)->decayTo, 93); // dead goblin -> pile of bones
	ASSERT_EQ(types.get(93)->decayTo, NO_ITEM);
	types.getMutable(92)->decayTime = 60;
	types.getMutable(93)->decayTime = 60;
	const Position where = game->map().spawn;
	const auto find = [&](uint16_t id) -> const Item* {
		const Tile* tile = game->map().getTile(where);
		if (!tile) {
			return nullptr;
		}
		for (const Item& item : tile->items()) {
			if (item.typeId == id) {
				return &item;
			}
		}
		return nullptr;
	};
	Item corpse(92);
	corpse.actionId = 77;
	corpse.properties = {{"killer", "Knight"}};
	ASSERT_TRUE(game->addItem(where, corpse));
	ASSERT_NE(find(92), nullptr);
	EXPECT_EQ(game->itemDecay().activeCount(), 1u);

	ASSERT_TRUE(pump([&] { return find(93) != nullptr; }, 3000ms));
	EXPECT_EQ(find(92), nullptr);
	EXPECT_EQ(find(93)->actionId, 77);
	ASSERT_NE(find(93)->property("killer"), nullptr);
	EXPECT_EQ(*find(93)->property("killer"), "Knight");
	EXPECT_EQ(game->itemDecay().activeCount(), 1u); // the bones decay on their own

	ASSERT_TRUE(pump([&] { return find(93) == nullptr; }, 3000ms));
	EXPECT_EQ(game->itemDecay().activeCount(), 0u);
}

TEST_F(World, CarriedItemsDecayAndSaveTheTimeLeft)
{
	auto client = enter("test@example.com", "TestPassword123");
	ASSERT_TRUE(client->inWorld);
	ItemTypes& types = game->mutableItems();
	types.getMutable(91)->decayTime = 60; // dead wolf -> dead rat (which takes long)
	types.getMutable(91)->decayTo = 90;
	types.getMutable(90)->decayTime = 600000;
	types.getMutable(90)->decayTo = NO_ITEM;
	Player* player = game->getPlayerByName("Knight");
	ASSERT_NE(player, nullptr);
	ASSERT_EQ(game->giveItem(*player, Item(91)), 1);
	const auto carried = [&](uint16_t id) {
		for (size_t slot = 0; slot < client->world.inventory.slotCount(); ++slot) {
			if (client->world.inventory.slot(slot) && client->world.inventory.slot(slot)->typeId == id) {
				return true;
			}
		}
		return false;
	};
	ASSERT_TRUE(pump([&] { return carried(91); }));
	ASSERT_TRUE(pump([&] { return carried(90) && !carried(91); }, 3000ms));

	game->savePlayer(*player);
	std::ifstream saved(playersDirectory / "Knight.lua");
	std::stringstream text;
	text << saved.rdbuf();
	EXPECT_NE(text.str().find("id = 90, decay = "), std::string::npos) << text.str();
}
