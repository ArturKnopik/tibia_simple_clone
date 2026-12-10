#include "Accounts.h"
#include "Config.h"
#include "Core/Log.h"
#include "Core/Paths.h"
#include "Game.h"
#include "ScriptEngine.h"
#include "Server.h"

#include <boost/asio.hpp>
#include <functional>
#include <iostream>
#include <optional>
#include <thread>

using namespace g2d;
namespace asio = boost::asio;

namespace {

struct CommandLine
{
	std::filesystem::path configFile;
	int portOverride = -1;
};

void usage()
{
	std::cout << "Game2D Server\n"
	             "  --config <file>          server config (default Server/config/config.lua or config/config.lua)\n"
	             "  --port <n>               override port\n";
}

// Returns an exit code when the program should stop right away (help, errors).
std::optional<int> parseArgs(int argc, char** argv, CommandLine& commandLine)
{
	for (int i = 1; i < argc; ++i) {
		const std::string argument = argv[i];
		if (argument == "--config" && i + 1 < argc) {
			commandLine.configFile = argv[++i];
		} else if (argument == "--port" && i + 1 < argc) {
			commandLine.portOverride = std::atoi(argv[++i]);
		} else {
			usage();
			return argument == "--help" ? 0 : 1;
		}
	}
	return std::nullopt;
}

bool loadConfig(const CommandLine& commandLine, ServerConfig& config)
{
	std::string error;
	if (!config.load(commandLine.configFile, error)) {
		log::error("{}", error);
		return false;
	}
	if (commandLine.portOverride >= 0) {
		config.port = uint16_t(commandLine.portOverride);
	}
	log::info("Data root: {}", config.root.string());
	return true;
}

bool loadAccounts(const ServerConfig& config, AccountStore& accounts)
{
	const auto result = accounts.load(config.resolve(config.accountsFile));
	for (const auto& warning : result.warnings) {
		log::warn("accounts.txt {}", warning);
	}
	if (!result.ok) {
		log::error("{}", result.error);
		return false;
	}
	log::info("Loaded {} accounts", accounts.size());
	return true;
}

void listPlayers(Game& game)
{
	for (Player* player : game.players()) {
		log::info("  {} at {}", player->name(), player->position.str());
	}
	log::info("{} player(s) online", game.players().size());
}

bool isQuitCommand(const std::string& line) { return line == "quit" || line == "exit"; }

// Runs on the game thread.
void executeCommand(const std::string& line, Game& game, const std::function<void()>& stopAll)
{
	if (line == "reload") {
		log::info("{}", game.reloadScripts() ? "Scripts reloaded" : "Scripts reloaded with errors");
	} else if (line == "players") {
		listPlayers(game);
	} else if (line.rfind("broadcast ", 0) == 0) {
		game.broadcast(line.substr(10));
	} else if (line.rfind("lua ", 0) == 0) {
		std::string error;
		if (!game.scripts().runString(line.substr(4), error)) {
			log::error("lua: {}", error);
		}
	} else if (isQuitCommand(line)) {
		stopAll();
	} else {
		log::info("commands: reload | players | broadcast <text> | lua <code> | quit");
	}
}

// Console commands are read on a separate thread and executed on the game thread.
void startConsole(asio::io_context& io, Game& game, std::function<void()> stopAll)
{
	std::thread console([&io, &game, stopAll = std::move(stopAll)] {
		std::string line;
		while (std::getline(std::cin, line)) {
			if (line.empty()) {
				continue;
			}
			asio::post(io, [&game, stopAll, line] { executeCommand(line, game, stopAll); });
			if (isQuitCommand(line)) {
				break;
			}
		}
	});
	console.detach();
}

} // namespace

int main(int argc, char** argv)
{
	ServerConfig config;
	config.root = findDataRoot(argv[0]);
	// Source tree keeps the config in Server/config/, a deployed server next to the executable in config/.
	CommandLine commandLine{config.root / "Server" / "config" / "config.lua"};
	if (!std::filesystem::exists(commandLine.configFile)) {
		commandLine.configFile = config.root / "config" / "config.lua";
	}
	if (const auto exitCode = parseArgs(argc, argv, commandLine)) {
		return *exitCode;
	}
	AccountStore accounts;
	if (!loadConfig(commandLine, config) || !loadAccounts(config, accounts)) {
		return 1;
	}

	asio::io_context io;
	Game game(io, config);
	std::string error;
	if (!game.init(error)) {
		log::error("World init failed: {}", error);
		return 1;
	}
	Server server(io, game, accounts, config);
	if (!server.listen(error)) {
		log::error("{}", error);
		return 1;
	}
	game.start();

	asio::signal_set signals(io, SIGINT, SIGTERM);
	const std::function<void()> stopAll = [&] {
		log::info("Shutting down...");
		game.shutdown();
		server.stop();
		signals.cancel();
		// let pending writes flush, then stop
		auto timer = std::make_shared<asio::steady_timer>(io, std::chrono::milliseconds(300));
		timer->async_wait([timer, &io](auto) { io.stop(); });
	};
	signals.async_wait([&](boost::system::error_code errorCode, int) {
		if (!errorCode) {
			stopAll();
		}
	});
	startConsole(io, game, stopAll);

	io.run();
	log::info("Server stopped");
	return 0;
}
