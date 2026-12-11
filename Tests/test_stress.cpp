// Server stress test: logs in N simulated players straight into Game (no sockets), lets them walk, attack
// monsters and talk, and runs X game ticks while measuring how long each tick takes.
//
// StressTest.Smoke runs with every test pass (few players, unpaced) so the harness keeps working.
// StressTest.DISABLED_Benchmark is the real measurement; run it explicitly:
//
//   $env:G2D_STRESS_PLAYERS = 500; $env:G2D_STRESS_TICKS = 1200
//   .\build\bin\Release\Tests.exe --gtest_filter=StressTest.* --gtest_also_run_disabled_tests
//
// Environment variables (all optional):
//   G2D_STRESS_PLAYERS   players logged in                                   (default 200)
//   G2D_STRESS_TICKS     game ticks to run                                   (default 1200 = 60 s at 20 ticks/s)
//   G2D_STRESS_PACED     1 = one tick every 50 ms like the real server, 0 = back to back (default 1)
//                        Unpaced runs do less work per tick: walks, attacks and monster thinking wait for
//                        wall-clock time, so use paced runs for real numbers.
//   G2D_STRESS_MONSTERS  1 = spawns from Lua/world/spawns.lua are active     (default 1)
//   G2D_STRESS_CLUSTER   1 = every player near the map spawn (all see each other, worst case for
//                        broadcasts), 0 = spread over the whole map          (default 0)
//   G2D_STRESS_CSV       file to write the per-tick timings to (tick, input us, tick us, bytes)
#include "Accounts.h"
#include "Core/Paths.h"
#include "Game.h"
#include "ScriptEngine.h"

#include <algorithm>
#include <boost/asio.hpp>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <random>
#include <thread>

using namespace g2d;
using namespace std::chrono_literals;

namespace {

using Clock = std::chrono::steady_clock;

struct TrafficTotals
{
	uint64_t messages = 0;
	uint64_t bytes = 0;
	uint64_t kicks = 0;
};

// Stands in for a network session: counts what the server would have sent.
class CountingSink : public ClientSink
{
public:
	explicit CountingSink(TrafficTotals& totals) : m_totals(totals) {}
	void sendRaw(std::vector<uint8_t> message) override
	{
		++m_totals.messages;
		m_totals.bytes += message.size();
	}
	void kick(const std::string&) override { ++m_totals.kicks; }

private:
	TrafficTotals& m_totals;
};

struct StressOptions
{
	int players = 200;
	int ticks = 1200;
	bool paced = true;
	bool monsters = true;
	bool cluster = false;
	std::string csvFile;
};

int environmentInt(const char* name, int fallback)
{
	const char* value = std::getenv(name);
	return value && *value ? std::atoi(value) : fallback;
}

std::string environmentString(const char* name)
{
	const char* value = std::getenv(name);
	return value ? value : "";
}

// A simulated player: keeps walking in one direction for a while, attacks monsters it sees, talks now and then.
struct Bot
{
	uint32_t playerId = 0;
	Direction direction = Direction::North;
};

struct TimingSummary
{
	double minimum = 0, average = 0, median = 0, percentile95 = 0, percentile99 = 0, maximum = 0;
};

TimingSummary summarize(std::vector<double> microseconds)
{
	TimingSummary summary;
	if (microseconds.empty()) {
		return summary;
	}
	std::sort(microseconds.begin(), microseconds.end());
	const auto at = [&](double fraction) {
		return microseconds[std::min(microseconds.size() - 1, size_t(fraction * double(microseconds.size())))];
	};
	double sum = 0;
	for (double value : microseconds) {
		sum += value;
	}
	summary.minimum = microseconds.front();
	summary.average = sum / double(microseconds.size());
	summary.median = at(0.50);
	summary.percentile95 = at(0.95);
	summary.percentile99 = at(0.99);
	summary.maximum = microseconds.back();
	return summary;
}

void printTimingRow(const char* label, const TimingSummary& summary)
{
	std::printf("  %-18s %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f\n", label, summary.minimum / 1000.0,
	            summary.average / 1000.0, summary.median / 1000.0, summary.percentile95 / 1000.0,
	            summary.percentile99 / 1000.0, summary.maximum / 1000.0);
}

double elapsedMicroseconds(Clock::time_point from, Clock::time_point to)
{
	return std::chrono::duration<double, std::micro>(to - from).count();
}

class StressTest : public ::testing::Test
{
protected:
	void TearDown() override
	{
		game.reset();
		if (!playersDirectory.empty()) {
			std::filesystem::remove_all(playersDirectory);
		}
	}

	void run(const StressOptions& options)
	{
		ServerConfig config;
		config.root = findDataRoot();
		config.port = 0;
		config.maxPlayers = options.players;
		config.spawnMonsters = options.monsters;
		playersDirectory = std::filesystem::temp_directory_path() / "g2d_stress_players";
		std::filesystem::remove_all(playersDirectory);
		config.playersDirectory = playersDirectory.string();

		game = std::make_unique<Game>(ioContext, config);
		std::string error;
		ASSERT_TRUE(game->init(error)) << error;
		ASSERT_EQ(game->scripts().errorCount(), 0u);
		// Starts the tick timer too, but ioContext is never run: the loop below calls tick() itself.
		game->start();

		std::mt19937 random(12345);
		const std::vector<Position> startPositions = pickStartPositions(options, random);
		ASSERT_FALSE(startPositions.empty()) << "no free tile to place players on";

		// --- login
		TrafficTotals traffic;
		std::vector<Bot> bots;
		const auto loginStart = Clock::now();
		for (int playerIndex = 0; playerIndex < options.players; ++playerIndex) {
			char characterName[32];
			std::snprintf(characterName, sizeof(characterName), "Stress%04d", playerIndex);
			Account account{.login = std::string(characterName) + "@stress.test",
			                .password = "unused",
			                .characterName = characterName,
			                .outfit = uint16_t(playerIndex % 4)};
			ASSERT_TRUE(game->claimAccount(account.login));
			Player* player = game->enterWorld(std::make_shared<CountingSink>(traffic), account, error);
			ASSERT_NE(player, nullptr) << characterName << ": " << error;
			const Position& start = startPositions[size_t(playerIndex) % startPositions.size()];
			if (const auto free = game->findFreePosition(start, 2)) {
				game->teleportCreature(*player, *free);
			}
			bots.push_back({player->id(), Direction(random() % 4)});
		}
		const double loginMicroseconds = elapsedMicroseconds(loginStart, Clock::now());
		const uint64_t loginBytes = traffic.bytes;

		// --- ticks
		std::vector<double> inputMicroseconds, tickMicroseconds, totalMicroseconds;
		std::vector<uint64_t> bytesPerTick;
		inputMicroseconds.reserve(size_t(options.ticks));
		tickMicroseconds.reserve(size_t(options.ticks));
		totalMicroseconds.reserve(size_t(options.ticks));
		bytesPerTick.reserve(size_t(options.ticks));
		size_t peakMonsters = 0;
		int ticksOverBudget = 0;
		const double budgetMicroseconds = std::chrono::duration<double, std::micro>(Game::TICK_DURATION).count();

		auto nextTickAt = Clock::now();
		const auto runStart = nextTickAt;
		for (int tickIndex = 0; tickIndex < options.ticks; ++tickIndex) {
			if (options.paced) {
				std::this_thread::sleep_until(nextTickAt);
				nextTickAt += Game::TICK_DURATION;
			}
			const uint64_t bytesBefore = traffic.bytes;
			const auto inputStart = Clock::now();
			simulatePlayerInput(bots, tickIndex, random);
			const auto tickStart = Clock::now();
			game->tick();
			const auto tickEnd = Clock::now();

			inputMicroseconds.push_back(elapsedMicroseconds(inputStart, tickStart));
			tickMicroseconds.push_back(elapsedMicroseconds(tickStart, tickEnd));
			totalMicroseconds.push_back(elapsedMicroseconds(inputStart, tickEnd));
			bytesPerTick.push_back(traffic.bytes - bytesBefore);
			if (totalMicroseconds.back() > budgetMicroseconds) {
				++ticksOverBudget;
			}
			peakMonsters = std::max(peakMonsters, game->monsterIds().size());
			if (options.paced && Clock::now() > nextTickAt) {
				nextTickAt = Clock::now(); // fell behind: the real timer would also start the next tick late
			}
		}
		const double runSeconds = std::chrono::duration<double>(Clock::now() - runStart).count();

		EXPECT_EQ(game->players().size(), size_t(options.players)) << "players were lost during the run";
		EXPECT_EQ(traffic.kicks, 0u);

		// --- logout (saves every player)
		const auto shutdownStart = Clock::now();
		game->shutdown();
		const double shutdownMicroseconds = elapsedMicroseconds(shutdownStart, Clock::now());

		uint64_t tickBytes = 0;
		for (uint64_t bytes : bytesPerTick) {
			tickBytes += bytes;
		}
		const double ticksDone = std::max(1.0, double(options.ticks));

		std::printf("\n=== Stress test: %d players, %d ticks (%s, monsters %s, %s) ===\n", options.players,
		            options.ticks, options.paced ? "paced 50 ms" : "unpaced", options.monsters ? "on" : "off",
		            options.cluster ? "clustered" : "spread");
		std::printf("  login of all players : %.1f ms (%.3f ms per player, %.1f KiB sent)\n",
		            loginMicroseconds / 1000.0, loginMicroseconds / 1000.0 / std::max(1, options.players),
		            double(loginBytes) / 1024.0);
		std::printf("  run                  : %.2f s wall, %.1f ticks/s achieved\n", runSeconds,
		            ticksDone / std::max(runSeconds, 1e-9));
		std::printf("  monsters (peak)      : %zu\n", peakMonsters);
		std::printf("\n  time per tick [ms]       min       avg    median       p95       p99       max\n");
		printTimingRow("player input", summarize(inputMicroseconds));
		printTimingRow("game tick", summarize(tickMicroseconds));
		printTimingRow("input + tick", summarize(totalMicroseconds));
		std::printf("\n  ticks over the %.0f ms budget: %d of %d (%.2f%%)\n", budgetMicroseconds / 1000.0,
		            ticksOverBudget, options.ticks, 100.0 * ticksOverBudget / ticksDone);
		std::printf("  outgoing traffic     : %.1f KiB per tick, %.2f KiB/s per player, %llu messages total\n",
		            double(tickBytes) / 1024.0 / ticksDone,
		            double(tickBytes) / 1024.0 / std::max(runSeconds, 1e-9) / std::max(1, options.players),
		            static_cast<unsigned long long>(traffic.messages));
		std::printf("  shutdown (save all)  : %.1f ms\n\n", shutdownMicroseconds / 1000.0);

		RecordProperty("players", options.players);
		RecordProperty("ticks", options.ticks);
		RecordProperty("tick_avg_us", int(summarize(totalMicroseconds).average));
		RecordProperty("tick_p99_us", int(summarize(totalMicroseconds).percentile99));
		RecordProperty("ticks_over_budget", ticksOverBudget);

		if (!options.csvFile.empty()) {
			std::ofstream csv(options.csvFile);
			csv << "tick,input_us,tick_us,total_us,bytes\n";
			for (size_t tickIndex = 0; tickIndex < tickMicroseconds.size(); ++tickIndex) {
				csv << tickIndex << ',' << inputMicroseconds[tickIndex] << ',' << tickMicroseconds[tickIndex] << ','
				    << totalMicroseconds[tickIndex] << ',' << bytesPerTick[tickIndex] << '\n';
			}
			std::printf("  per-tick timings written to %s\n\n", options.csvFile.c_str());
		}
	}

	// Free walkable tiles outside protection zones and away from stairs/holes, shuffled.
	std::vector<Position> pickStartPositions(const StressOptions& options, std::mt19937& random)
	{
		const Position center = game->map().spawn;
		constexpr int CLUSTER_RADIUS = 12;
		std::vector<Position> positions;
		game->map().forEachTile([&](const Tile& tile) {
			const Position& position = tile.position();
			if (options.cluster && (position.z != center.z || std::abs(position.x - center.x) > CLUSTER_RADIUS ||
			                        std::abs(position.y - center.y) > CLUSTER_RADIUS)) {
				return;
			}
			if (tile.isFree(game->items()) && !tile.transitionItem() && !game->isProtectionZone(position)) {
				positions.push_back(position);
			}
		});
		if (positions.empty() && options.cluster) {
			positions.push_back(center); // only a protection zone around the spawn
		}
		std::shuffle(positions.begin(), positions.end(), random);
		return positions;
	}

	// What the clients would send between two ticks.
	void simulatePlayerInput(std::vector<Bot>& bots, int tickIndex, std::mt19937& random)
	{
		std::uniform_int_distribution<int> percent(0, 99);
		for (Bot& bot : bots) {
			Player* player = game->getPlayer(bot.playerId);
			if (!player) {
				continue;
			}
			if (percent(random) < 15) {
				bot.direction = Direction(random() % 4);
			}
			if (percent(random) < 50) {
				game->playerWalk(bot.playerId, bot.direction);
			}
			// look for a monster to attack about twice a second, staggered over the players
			if (player->attackTarget == 0 && (tickIndex + int(bot.playerId)) % 10 == 0) {
				attackNearbyMonster(*player);
			}
			if (percent(random) == 0 && random() % 4 == 0) {
				game->playerSay(bot.playerId, "hello from the stress test");
			}
		}
	}

	void attackNearbyMonster(Player& player)
	{
		constexpr int SEARCH_RADIUS = 6;
		const Position& position = player.position;
		uint32_t monsterId = 0;
		game->map().forEachCreatureIn(position.x - SEARCH_RADIUS, position.y - SEARCH_RADIUS,
		                              position.x + SEARCH_RADIUS, position.y + SEARCH_RADIUS, position.z, position.z,
		                              [&](uint32_t creatureId) {
			                              if (monsterId == 0) {
				                              const Creature* creature = game->getCreature(creatureId);
				                              if (creature && creature->isMonster()) {
					                              monsterId = creatureId;
				                              }
			                              }
		                              });
		if (monsterId != 0) {
			game->playerAttack(player.id(), monsterId);
		}
	}

	boost::asio::io_context ioContext;
	std::unique_ptr<Game> game;
	std::filesystem::path playersDirectory;
};

} // namespace

// Quick run with every test pass: keeps the stress harness compiling and working.
TEST_F(StressTest, Smoke)
{
	StressOptions options;
	options.players = 20;
	options.ticks = 40;
	options.paced = false;
	run(options);
}

// The real measurement, configured by the G2D_STRESS_* environment variables (see the top of this file).
TEST_F(StressTest, DISABLED_Benchmark)
{
	StressOptions options;
	options.players = environmentInt("G2D_STRESS_PLAYERS", options.players);
	options.ticks = environmentInt("G2D_STRESS_TICKS", options.ticks);
	options.paced = environmentInt("G2D_STRESS_PACED", 1) != 0;
	options.monsters = environmentInt("G2D_STRESS_MONSTERS", 1) != 0;
	options.cluster = environmentInt("G2D_STRESS_CLUSTER", 0) != 0;
	options.csvFile = environmentString("G2D_STRESS_CSV");
	run(options);
}
