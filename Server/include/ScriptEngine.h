#pragma once
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "Core/Position.h"
#include "Item/Item.h"

namespace g2d {

class Game;
class Creature;
class Player;
class Npc;

// LuaJIT scripting layer (sol2). Scripts only reach the world through validated Game methods
// and hold creatures as id handles, so a stale reference can never touch freed memory.
class ScriptEngine {
public:
    explicit ScriptEngine(Game& game);
    ~ScriptEngine();

    // Loads Lua/events/*.lua, Lua/scripts/*.lua and the map scripts. Errors are logged, never fatal.
    bool load(const std::filesystem::path& luaDir, const std::vector<std::pair<std::string, std::string>>& mapScripts);
    bool reload();
    size_t errorCount() const { return errors_; }

    // --- events (all exception-safe)
    void onStartup();
    void onPlayerLogin(Player& p);
    void onPlayerLogout(Player& p);
    void onPlayerMove(Player& p, const Position& from, const Position& to);
    void onPlayerEnterMap(Player& p, const std::string& mapId);
    bool onTransition(Player& p, const Transition& t, const Position& from);  // false = cancel
    void onStepIn(Creature& c, uint16_t actionId, const Position& pos);
    bool onUse(Player& p, uint16_t actionId, const Position& pos, uint16_t itemId);  // true = handled
    bool onPlayerSay(Player& p, const std::string& text);                            // true = consumed
    void onNpcThink(Npc& npc);
    void onNpcHear(Npc& npc, Player& p, const std::string& text);
    void onNpcRemoved(uint32_t npcId);
    void onPlayerKill(Player& p, const std::string& monsterName, uint32_t monsterId);
    void onPlayerDeath(Player& p, const std::string& killerName);

    void tick(std::chrono::steady_clock::time_point now);  // runs due timers

    // Executes a chunk of Lua (console / tests). Returns false and sets error on failure.
    bool runString(const std::string& code, std::string& error);

private:
    struct Impl;

    // --- setup (ScriptEngine.cpp)
    void openSandbox();
    void registerConstants();
    void registerCreatureApi();
    void registerScriptFunctions();
    void registerGameApi();
    void registerNpcApi();
    size_t runScripts();
    size_t runDirectory(const std::filesystem::path& dir);
    void runFile(const std::filesystem::path& file);
    void bindGlobalHandlers();
    void clearHandlers();

    // Calls every handler registered for `event` (a copy, so handlers may register more).
    template <class... Args>
    void fire(const char* event, Args&&... args);
    // Same, stops at the first handler returning `stopValue`; returns whether one did.
    template <class... Args>
    bool fireUntil(const char* event, bool stopValue, Args&&... args);

    std::unique_ptr<Impl> impl_;
    Game& game_;
    size_t errors_ = 0;
    std::filesystem::path luaDir_;
    std::vector<std::pair<std::string, std::string>> mapScripts_;
};

}  // namespace g2d
