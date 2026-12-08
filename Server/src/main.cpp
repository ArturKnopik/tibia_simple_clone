#include <boost/asio.hpp>
#include <functional>
#include <iostream>
#include <optional>
#include <thread>

#include "Accounts.h"
#include "Config.h"
#include "Core/Log.h"
#include "Core/Paths.h"
#include "Game.h"
#include "ScriptEngine.h"
#include "Server.h"

using namespace g2d;
namespace asio = boost::asio;

namespace {

struct CommandLine {
    std::filesystem::path configFile;
    int portOverride = -1;
};

void usage() {
    std::cout << "Game2D Server\n"
                 "  --config <file>          server config (default Server/config/server.json)\n"
                 "  --port <n>               override port\n"
                 "  --hash-password [pw]     print an Argon2id hash for accounts.txt (reads stdin if pw omitted)\n";
}

// --hash-password [pw]: prints the hash and returns the process exit code.
int hashPassword(int argc, char** argv, int& i) {
    std::string pw;
    if (i + 1 < argc) {
        pw = argv[++i];
    } else {
        std::getline(std::cin, pw);
    }
    if (pw.empty()) {
        std::cerr << "empty password\n";
        return 1;
    }
    std::cout << AccountStore::hashPassword(pw) << "\n";
    return 0;
}

// Returns an exit code when the program should stop right away (help, errors, --hash-password).
std::optional<int> parseArgs(int argc, char** argv, CommandLine& cmd) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--hash-password") {
            return hashPassword(argc, argv, i);
        }
        if (a == "--config" && i + 1 < argc) {
            cmd.configFile = argv[++i];
        } else if (a == "--port" && i + 1 < argc) {
            cmd.portOverride = std::atoi(argv[++i]);
        } else {
            usage();
            return a == "--help" ? 0 : 1;
        }
    }
    return std::nullopt;
}

bool loadConfig(const CommandLine& cmd, ServerConfig& config) {
    std::string error;
    if (!config.load(cmd.configFile, error)) {
        log::error("{}", error);
        return false;
    }
    if (cmd.portOverride >= 0) {
        config.port = uint16_t(cmd.portOverride);
    }
    log::info("Data root: {}", config.root.string());
    if (config.allowPlainPasswords) {
        log::warn("DEV MODE: plain-text passwords in accounts.txt are accepted");
    }
    return true;
}

bool loadAccounts(const ServerConfig& config, AccountStore& accounts) {
    const auto res = accounts.load(config.resolve(config.accountsFile), config.allowPlainPasswords);
    for (const auto& w : res.warnings) {
        log::warn("accounts.txt {}", w);
    }
    if (!res.ok) {
        log::error("{}", res.error);
        return false;
    }
    log::info("Loaded {} accounts", accounts.size());
    return true;
}

void listPlayers(Game& game) {
    for (Player* p : game.players()) {
        log::info("  {} at {}:{}", p->name(), p->map->id, p->pos.str());
    }
    log::info("{} player(s) online", game.players().size());
}

bool isQuitCommand(const std::string& line) {
    return line == "quit" || line == "exit";
}

// Runs on the game thread.
void executeCommand(const std::string& line, Game& game, const std::function<void()>& stopAll) {
    if (line == "reload") {
        log::info("{}", game.reloadScripts() ? "Scripts reloaded" : "Scripts reloaded with errors");
    } else if (line == "players") {
        listPlayers(game);
    } else if (line.rfind("broadcast ", 0) == 0) {
        game.broadcast(line.substr(10));
    } else if (line.rfind("lua ", 0) == 0) {
        std::string err;
        if (!game.scripts().runString(line.substr(4), err)) {
            log::error("lua: {}", err);
        }
    } else if (isQuitCommand(line)) {
        stopAll();
    } else {
        log::info("commands: reload | players | broadcast <text> | lua <code> | quit");
    }
}

// Console commands are read on a separate thread and executed on the game thread.
void startConsole(asio::io_context& io, Game& game, std::function<void()> stopAll) {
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

}  // namespace

int main(int argc, char** argv) {
    if (!AccountStore::initCrypto()) {
        log::error("libsodium init failed");
        return 1;
    }
    ServerConfig config;
    config.root = findDataRoot(argv[0]);
    CommandLine cmd{config.root / "Server" / "config" / "server.json"};
    if (const auto exitCode = parseArgs(argc, argv, cmd)) {
        return *exitCode;
    }
    AccountStore accounts;
    if (!loadConfig(cmd, config) || !loadAccounts(config, accounts)) {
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
        auto t = std::make_shared<asio::steady_timer>(io, std::chrono::milliseconds(300));
        t->async_wait([t, &io](auto) { io.stop(); });
    };
    signals.async_wait([&](boost::system::error_code ec, int) {
        if (!ec) {
            stopAll();
        }
    });
    startConsole(io, game, stopAll);

    io.run();
    log::info("Server stopped");
    return 0;
}
