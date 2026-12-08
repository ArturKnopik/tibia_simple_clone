#define SOL_ALL_SAFETIES_ON 1
#define SOL_LUAJIT 1
#include <sol/sol.hpp>

#include "ScriptEngine.h"

#include <algorithm>
#include <optional>
#include <unordered_map>

#include "Core/Log.h"
#include "Game.h"

namespace g2d {

using Clock = std::chrono::steady_clock;

namespace {

// Handle given to Lua instead of raw pointers: resolved on every call, safe after the creature is gone.
struct LuaCreature {
    uint32_t id = 0;
};

}  // namespace

struct ScriptEngine::Impl {
    sol::state lua;  // declared first: destroyed last
    std::unordered_map<std::string, std::vector<sol::protected_function>> events;
    struct Action {
        sol::protected_function stepIn, use;
    };
    std::unordered_map<uint16_t, Action> actions;
    struct Timer {
        uint32_t id;
        Clock::time_point due;
        sol::protected_function fn;
    };
    std::vector<Timer> timers;
    uint32_t nextTimer = 1;
    struct NpcScript {
        sol::protected_function think, hear;
        sol::table data;
    };
    std::unordered_map<uint32_t, NpcScript> npcs;
    Clock::time_point startTime = Clock::now();
};

namespace {

const char* const kEventNames[] = {"startup", "login", "logout", "move", "enterMap", "transition", "say", "kill", "death"};

sol::table posToLua(sol::state_view lua, const Position& p) {
    return lua.create_table_with("x", p.x, "y", p.y, "z", p.z);
}

Position posFromLua(const sol::table& t) {
    const int x = t.get_or("x", -1), y = t.get_or("y", -1), z = t.get_or("z", -1);
    if (x < 0 || y < 0 || z < 0 || x > 0xFFFF || y > 0xFFFF || z > MAX_Z) {
        throw std::runtime_error("invalid position table");
    }
    return {uint16_t(x), uint16_t(y), uint8_t(z)};
}

template <class... Args>
sol::protected_function_result safeCall(const sol::protected_function& fn, size_t& errors, const char* what, Args&&... args) {
    sol::protected_function_result r = fn(std::forward<Args>(args)...);
    if (!r.valid()) {
        sol::error err = r;
        ++errors;
        log::error("Lua error in {}: {}", what, err.what());
    }
    return r;
}

bool returnedBool(const sol::protected_function_result& r, bool value) {
    return r.valid() && r.get_type() == sol::type::boolean && r.get<bool>() == value;
}

bool isValidDirectionValue(int dir) {
    return dir >= 0 && dir <= 3;
}

std::optional<sol::protected_function> optionalFunction(const sol::table& def, const char* key) {
    if (auto f = def.get<sol::optional<sol::protected_function>>(key)) {
        return *f;
    }
    return std::nullopt;
}

// print() replacement that writes to the server log.
void luaPrint(sol::variadic_args va, sol::this_state ts) {
    sol::state_view lua(ts);
    sol::protected_function tostring = lua["tostring"];
    std::string line;
    for (auto v : va) {
        if (!line.empty()) {
            line += "\t";
        }
        sol::object o = v;
        auto r = tostring(o);
        line += r.valid() ? r.get<std::string>() : "?";
    }
    log::info("[lua] {}", line);
}

// ------------------------------------------------------------------ Creature usertype

void addCreatureQueries(sol::usertype<LuaCreature>& t, Game& g) {
    t["getId"] = [](LuaCreature& c) { return c.id; };
    t["isValid"] = [&g](LuaCreature& c) { return g.getCreature(c.id) != nullptr; };
    t["isPlayer"] = [&g](LuaCreature& c) {
        const Creature* cr = g.getCreature(c.id);
        return cr && cr->isPlayer();
    };
    t["isNpc"] = [&g](LuaCreature& c) {
        const Creature* cr = g.getCreature(c.id);
        return cr && cr->isNpc();
    };
    t["isMonster"] = [&g](LuaCreature& c) {
        const Creature* cr = g.getCreature(c.id);
        return cr && cr->isMonster();
    };
    t["getName"] = [&g](LuaCreature& c) -> sol::optional<std::string> {
        const Creature* cr = g.getCreature(c.id);
        if (!cr) {
            return sol::nullopt;
        }
        return cr->name();
    };
    t["getPosition"] = [&g](LuaCreature& c, sol::this_state ts) -> sol::object {
        const Creature* cr = g.getCreature(c.id);
        if (!cr) {
            return sol::nil;
        }
        return posToLua(ts, cr->pos);
    };
    t["getMapId"] = [&g](LuaCreature& c) -> sol::optional<std::string> {
        const Creature* cr = g.getCreature(c.id);
        if (!cr) {
            return sol::nullopt;
        }
        return cr->map->id;
    };
    t["getDirection"] = [&g](LuaCreature& c) -> int {
        const Creature* cr = g.getCreature(c.id);
        return cr ? int(cr->info.dir) : -1;
    };
}

void addCreatureStats(sol::usertype<LuaCreature>& t, Game& g) {
    t["getHealth"] = [&g](LuaCreature& c) -> int {
        const Creature* cr = g.getCreature(c.id);
        return cr ? cr->health : 0;
    };
    t["getMaxHealth"] = [&g](LuaCreature& c) -> int {
        const Creature* cr = g.getCreature(c.id);
        return cr ? cr->maxHealth : 0;
    };
    t["addHealth"] = [&g](LuaCreature& c, int amount) {
        Creature* cr = g.getCreature(c.id);
        if (cr && amount != 0) {
            g.changeHealth(*cr, nullptr, std::clamp(amount, -100000, 100000));
        }
    };
    t["getLevel"] = [&g](LuaCreature& c) -> int {
        const Player* p = g.getPlayer(c.id);
        return p ? p->level : 0;
    };
    t["getExperience"] = [&g](LuaCreature& c) -> int64_t {
        const Player* p = g.getPlayer(c.id);
        return p ? int64_t(p->experience) : 0;
    };
    t["addExperience"] = [&g](LuaCreature& c, int64_t amount) {
        Player* p = g.getPlayer(c.id);
        if (p && amount > 0) {
            g.addExperience(*p, uint64_t(amount));
        }
    };
}

void addCreatureActions(sol::usertype<LuaCreature>& t, Game& g) {
    t["sendMessage"] = [&g](LuaCreature& c, const std::string& text, sol::optional<int> type) {
        if (Player* p = g.getPlayer(c.id)) {
            g.sendTextMessage(*p, text, static_cast<MessageType>(std::clamp(type.value_or(0), 0, 3)));
        }
    };
    t["say"] = [&g](LuaCreature& c, const std::string& text) {
        if (Creature* cr = g.getCreature(c.id)) {
            g.creatureSay(*cr, text.substr(0, 255));
        }
    };
    t["teleport"] = [&g](LuaCreature& c, sol::table pos, sol::optional<std::string> mapId) {
        Creature* cr = g.getCreature(c.id);
        if (!cr) {
            return false;
        }
        return g.teleportCreature(*cr, mapId.value_or(cr->map->id), posFromLua(pos));
    };
    t["move"] = [&g](LuaCreature& c, int dir) {
        Creature* cr = g.getCreature(c.id);
        if (!cr || !isValidDirectionValue(dir) || Clock::now() < cr->nextStepAt) {
            return false;
        }
        return g.walkCreature(*cr, static_cast<Direction>(dir));
    };
    t["turn"] = [&g](LuaCreature& c, int dir) {
        Creature* cr = g.getCreature(c.id);
        if (cr && isValidDirectionValue(dir)) {
            g.turnCreature(*cr, static_cast<Direction>(dir));
        }
    };
}

void addCreatureStorage(sol::usertype<LuaCreature>& t, Game& g) {
    t["getStorage"] = [&g](LuaCreature& c, const std::string& key) -> sol::optional<int64_t> {
        const Player* p = g.getPlayer(c.id);
        if (!p) {
            return sol::nullopt;
        }
        const auto it = p->storage.find(key);
        if (it == p->storage.end()) {
            return sol::nullopt;
        }
        return it->second;
    };
    t["setStorage"] = [&g](LuaCreature& c, const std::string& key, sol::optional<int64_t> v) {
        Player* p = g.getPlayer(c.id);
        if (!p) {
            return;
        }
        if (v) {
            p->storage[key] = *v;
        } else {
            p->storage.erase(key);
        }
    };
}

// ------------------------------------------------------------------ Game table

void addGameQueries(sol::table& api, Game& g) {
    api.set_function("getPlayers", [&g](sol::this_state ts) {
        sol::state_view lua(ts);
        sol::table t = lua.create_table();
        int i = 1;
        for (Player* p : g.players()) {
            t[i++] = LuaCreature{p->id()};
        }
        return t;
    });
    api.set_function("getPlayerByName", [&g](const std::string& name) -> sol::optional<LuaCreature> {
        if (Player* p = g.getPlayerByName(name)) {
            return LuaCreature{p->id()};
        }
        return sol::nullopt;
    });
    api.set_function("getCreature", [&g](uint32_t id) -> sol::optional<LuaCreature> {
        if (g.getCreature(id)) {
            return LuaCreature{id};
        }
        return sol::nullopt;
    });
    api.set_function("isWalkable", [&g](const std::string& mapId, sol::table pos) {
        Map* m = g.getMap(mapId);
        const Tile* t = m ? m->getTile(posFromLua(pos)) : nullptr;
        return t && t->isFree(g.items());
    });
    api.set_function("getItemName", [&g](int id) -> std::string {
        const ItemType* t = id > 0 && id <= 0xFFFF ? g.items().get(uint16_t(id)) : nullptr;
        return t ? t->name : "";
    });
}

void addGameWorldApi(sol::table& api, Game& g) {
    api.set_function("broadcast", [&g](const std::string& text) { g.broadcast(text); });
    api.set_function("sendEffect", [&g](const std::string& mapId, sol::table pos, int effect) {
        if (Map* m = g.getMap(mapId)) {
            g.sendEffect(*m, posFromLua(pos), static_cast<Effect>(std::clamp(effect, 0, 2)));
        }
    });
    api.set_function("createItem", [&g](const std::string& mapId, sol::table pos, int itemId, sol::optional<int> count) {
        if (itemId <= 0 || itemId > 0xFFFF) {
            return false;
        }
        return g.addItem(mapId, posFromLua(pos), Item(uint16_t(itemId), uint8_t(std::clamp(count.value_or(1), 1, 255))));
    });
    api.set_function("removeItem", [&g](const std::string& mapId, sol::table pos, int itemId) {
        return itemId > 0 && itemId <= 0xFFFF && g.removeItem(mapId, posFromLua(pos), uint16_t(itemId));
    });
}

void addGameCreatureApi(sol::table& api, Game& g) {
    api.set_function("removeNpc", [&g](LuaCreature c) { g.removeNpc(c.id); });
    api.set_function("createMonster",
                     [&g](const std::string& name, const std::string& mapId, sol::table pos) -> sol::optional<LuaCreature> {
                         Monster* m = g.createMonster(name, mapId, posFromLua(pos));
                         if (!m) {
                             return sol::nullopt;
                         }
                         return LuaCreature{m->id()};
                     });
    api.set_function("removeCreature", [&g](LuaCreature c) {
        const Creature* cr = g.getCreature(c.id);
        if (cr && !cr->isPlayer()) {
            g.removeCreature(c.id);
        }
    });
}

}  // namespace

ScriptEngine::ScriptEngine(Game& game) : game_(game) {}

ScriptEngine::~ScriptEngine() {
    clearHandlers();
}

// Lua functions hold references into the state: drop them before the state goes away.
void ScriptEngine::clearHandlers() {
    if (!impl_) {
        return;
    }
    impl_->events.clear();
    impl_->actions.clear();
    impl_->timers.clear();
    impl_->npcs.clear();
}

bool ScriptEngine::load(const std::filesystem::path& luaDir, const std::vector<std::pair<std::string, std::string>>& mapScripts) {
    luaDir_ = luaDir;
    mapScripts_ = mapScripts;
    impl_ = std::make_unique<Impl>();
    openSandbox();
    registerConstants();
    registerCreatureApi();
    registerScriptFunctions();
    registerGameApi();
    errors_ = 0;
    const size_t count = runScripts();
    bindGlobalHandlers();
    log::info("LuaJIT ({}) loaded {} script files, {} actions, {} errors", LUAJIT_VERSION, count, impl_->actions.size(), errors_);
    return errors_ == 0;
}

// Standard libraries without file/process access.
void ScriptEngine::openSandbox() {
    auto& lua = impl_->lua;
    lua.open_libraries(sol::lib::base, sol::lib::package, sol::lib::string, sol::lib::table, sol::lib::math, sol::lib::bit32,
                       sol::lib::jit);
    lua["dofile"] = sol::nil;
    lua["loadfile"] = sol::nil;
    lua["package"]["path"] = (luaDir_ / "modules" / "?.lua").generic_string();
    lua["package"]["cpath"] = "";
    lua.set_function("print", &luaPrint);
}

void ScriptEngine::registerConstants() {
    auto& lua = impl_->lua;
    lua["DIRECTION_NORTH"] = 0;
    lua["DIRECTION_EAST"] = 1;
    lua["DIRECTION_SOUTH"] = 2;
    lua["DIRECTION_WEST"] = 3;
    lua["EFFECT_TELEPORT"] = 0;
    lua["EFFECT_PUFF"] = 1;
    lua["EFFECT_HEARTS"] = 2;
    lua["MESSAGE_STATUS"] = 0;
    lua["MESSAGE_EVENT"] = 1;
    lua["MESSAGE_WARNING"] = 2;
    lua["MESSAGE_LOOK"] = 3;
}

void ScriptEngine::registerCreatureApi() {
    sol::usertype<LuaCreature> type = impl_->lua.new_usertype<LuaCreature>("Creature", sol::no_constructor);
    addCreatureQueries(type, game_);
    addCreatureStats(type, game_);
    addCreatureActions(type, game_);
    addCreatureStorage(type, game_);
    Impl* im = impl_.get();
    type["data"] = [im](LuaCreature& c) -> sol::object {
        const auto it = im->npcs.find(c.id);
        if (it == im->npcs.end()) {
            return sol::nil;
        }
        return it->second.data;
    };
}

// registerEvent, registerAction, addEvent, stopEvent.
void ScriptEngine::registerScriptFunctions() {
    auto& lua = impl_->lua;
    Impl* im = impl_.get();
    lua.set_function("registerEvent", [im](const std::string& name, sol::protected_function fn) {
        if (std::find(std::begin(kEventNames), std::end(kEventNames), name) == std::end(kEventNames)) {
            throw std::runtime_error("unknown event '" + name + "'");
        }
        im->events[name].push_back(std::move(fn));
    });
    lua.set_function("registerAction", [im](sol::table def) {
        const int aid = def.get_or("actionId", 0);
        if (aid <= 0 || aid > 0xFFFF) {
            throw std::runtime_error("registerAction: invalid actionId");
        }
        auto& action = im->actions[uint16_t(aid)];
        if (auto f = optionalFunction(def, "onStepIn")) {
            action.stepIn = *f;
        }
        if (auto f = optionalFunction(def, "onUse")) {
            action.use = *f;
        }
    });
    lua.set_function("addEvent", [im](int ms, sol::protected_function fn) {
        const uint32_t id = im->nextTimer++;
        im->timers.push_back({id, Clock::now() + std::chrono::milliseconds(std::max(0, ms)), std::move(fn)});
        return id;
    });
    lua.set_function("stopEvent", [im](uint32_t id) {
        const auto it = std::remove_if(im->timers.begin(), im->timers.end(), [&](auto& t) { return t.id == id; });
        const bool found = it != im->timers.end();
        im->timers.erase(it, im->timers.end());
        return found;
    });
}

void ScriptEngine::registerGameApi() {
    sol::table api = impl_->lua.create_named_table("Game");
    addGameQueries(api, game_);
    addGameWorldApi(api, game_);
    addGameCreatureApi(api, game_);
    Impl* im = impl_.get();
    api.set_function("time", [im] { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - im->startTime).count(); });
    registerNpcApi();
}

// Game.createNpc{name, outfit, map, pos, radius, onThink, onHear}
void ScriptEngine::registerNpcApi() {
    sol::table api = impl_->lua["Game"];
    Game& g = game_;
    Impl* im = impl_.get();
    api.set_function("createNpc", [&g, im](sol::table def) -> sol::optional<LuaCreature> {
        const std::string name = def.get_or<std::string>("name", "NPC");
        Npc* n = g.createNpc(name, uint16_t(def.get_or("outfit", 2)), def.get_or<std::string>("map", g.config().startMap),
                             posFromLua(def.get<sol::table>("pos")));
        if (!n) {
            return sol::nullopt;
        }
        n->wanderRadius = std::clamp(def.get_or("radius", 3), 0, 20);
        Impl::NpcScript s;
        if (auto f = optionalFunction(def, "onThink")) {
            s.think = *f;
        }
        if (auto f = optionalFunction(def, "onHear")) {
            s.hear = *f;
        }
        s.data = im->lua.create_table();
        im->npcs[n->id()] = std::move(s);
        return LuaCreature{n->id()};
    });
}

// ------------------------------------------------------------------ script files

size_t ScriptEngine::runScripts() {
    auto& lua = impl_->lua;
    size_t count = runDirectory(luaDir_ / "events");
    count += runDirectory(luaDir_ / "scripts");
    for (const auto& [mapId, script] : mapScripts_) {
        lua["CURRENT_MAP"] = mapId;
        runFile(luaDir_ / "scripts" / script);
        ++count;
    }
    lua["CURRENT_MAP"] = sol::nil;
    return count;
}

// Runs every *.lua of a directory in name order; returns how many there were.
size_t ScriptEngine::runDirectory(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.is_regular_file() && e.path().extension() == ".lua") {
            files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        runFile(f);
    }
    return files.size();
}

void ScriptEngine::runFile(const std::filesystem::path& file) {
    auto r = impl_->lua.safe_script_file(file.string(), sol::script_pass_on_error);
    if (!r.valid()) {
        sol::error err = r;
        ++errors_;
        log::error("Lua load error {}: {}", file.string(), err.what());
    }
}

// Plain global handlers are supported as well (onPlayerEnter, onPlayerMove, onTransition, ...).
void ScriptEngine::bindGlobalHandlers() {
    static const std::pair<const char*, const char*> kGlobals[] = {{"onPlayerEnter", "login"},
                                                                   {"onPlayerLogout", "logout"},
                                                                   {"onPlayerMove", "move"},
                                                                   {"onTransition", "transition"},
                                                                   {"onPlayerEnterMap", "enterMap"}};
    for (const auto& [fnName, event] : kGlobals) {
        sol::object o = impl_->lua[fnName];
        if (o.is<sol::protected_function>()) {
            impl_->events[event].push_back(o.as<sol::protected_function>());
        }
    }
}

bool ScriptEngine::reload() {
    log::info("Reloading Lua scripts...");
    clearHandlers();
    impl_.reset();
    return load(luaDir_, mapScripts_);
}

bool ScriptEngine::runString(const std::string& code, std::string& error) {
    if (!impl_) {
        error = "scripts not loaded";
        return false;
    }
    auto r = impl_->lua.safe_script(code, sol::script_pass_on_error);
    if (!r.valid()) {
        sol::error e = r;
        error = e.what();
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ events

template <class... Args>
void ScriptEngine::fire(const char* event, Args&&... args) {
    if (!impl_) {
        return;
    }
    const auto it = impl_->events.find(event);
    if (it == impl_->events.end()) {
        return;
    }
    const auto handlers = it->second;
    for (const auto& fn : handlers) {
        safeCall(fn, errors_, event, args...);
    }
}

template <class... Args>
bool ScriptEngine::fireUntil(const char* event, bool stopValue, Args&&... args) {
    if (!impl_) {
        return false;
    }
    const auto it = impl_->events.find(event);
    if (it == impl_->events.end()) {
        return false;
    }
    const auto handlers = it->second;
    for (const auto& fn : handlers) {
        if (returnedBool(safeCall(fn, errors_, event, args...), stopValue)) {
            return true;
        }
    }
    return false;
}

void ScriptEngine::onStartup() {
    fire("startup");
}

void ScriptEngine::onPlayerLogin(Player& p) {
    fire("login", LuaCreature{p.id()});
}

void ScriptEngine::onPlayerLogout(Player& p) {
    fire("logout", LuaCreature{p.id()});
}

void ScriptEngine::onPlayerMove(Player& p, const Position& from, const Position& to) {
    if (!impl_) {
        return;
    }
    fire("move", LuaCreature{p.id()}, posToLua(impl_->lua, from), posToLua(impl_->lua, to));
}

void ScriptEngine::onPlayerEnterMap(Player& p, const std::string& mapId) {
    fire("enterMap", LuaCreature{p.id()}, mapId);
}

bool ScriptEngine::onTransition(Player& p, const Transition& t, const Position& from) {
    if (!impl_) {
        return true;
    }
    auto& lua = impl_->lua;
    sol::table info = lua.create_table_with("type", transitionTypeName(t.type), "dest", posToLua(lua, t.dest), "map", t.destMap, "from",
                                            posToLua(lua, from));
    const bool cancelled = fireUntil("transition", false, LuaCreature{p.id()}, info);
    return !cancelled;
}

void ScriptEngine::onStepIn(Creature& c, uint16_t actionId, const Position& pos) {
    if (!impl_) {
        return;
    }
    const auto it = impl_->actions.find(actionId);
    if (it == impl_->actions.end() || !it->second.stepIn.valid()) {
        return;
    }
    const auto fn = it->second.stepIn;  // copy: the script may re-register actions
    safeCall(fn, errors_, "onStepIn", LuaCreature{c.id()}, posToLua(impl_->lua, pos), actionId);
}

bool ScriptEngine::onUse(Player& p, uint16_t actionId, const Position& pos, uint16_t itemId) {
    if (!impl_) {
        return false;
    }
    const auto it = impl_->actions.find(actionId);
    if (it == impl_->actions.end() || !it->second.use.valid()) {
        return false;
    }
    const auto fn = it->second.use;
    auto r = safeCall(fn, errors_, "onUse", LuaCreature{p.id()}, posToLua(impl_->lua, pos), itemId, actionId);
    return !returnedBool(r, false);  // handled unless the script explicitly returns false
}

bool ScriptEngine::onPlayerSay(Player& p, const std::string& text) {
    return fireUntil("say", true, LuaCreature{p.id()}, text);
}

void ScriptEngine::onNpcThink(Npc& npc) {
    if (!impl_) {
        return;
    }
    const auto it = impl_->npcs.find(npc.id());
    if (it == impl_->npcs.end() || !it->second.think.valid()) {
        return;
    }
    const auto fn = it->second.think;
    safeCall(fn, errors_, "npc onThink", LuaCreature{npc.id()});
}

void ScriptEngine::onNpcHear(Npc& npc, Player& p, const std::string& text) {
    if (!impl_) {
        return;
    }
    const auto it = impl_->npcs.find(npc.id());
    if (it == impl_->npcs.end() || !it->second.hear.valid()) {
        return;
    }
    const auto fn = it->second.hear;
    safeCall(fn, errors_, "npc onHear", LuaCreature{npc.id()}, LuaCreature{p.id()}, text);
}

void ScriptEngine::onPlayerKill(Player& p, const std::string& monsterName, uint32_t monsterId) {
    fire("kill", LuaCreature{p.id()}, monsterName, monsterId);
}

void ScriptEngine::onPlayerDeath(Player& p, const std::string& killerName) {
    fire("death", LuaCreature{p.id()}, killerName);
}

void ScriptEngine::onNpcRemoved(uint32_t npcId) {
    if (impl_) {
        impl_->npcs.erase(npcId);
    }
}

// Runs due timers in (due time, id) order; timers added by a callback run on a later tick.
void ScriptEngine::tick(Clock::time_point now) {
    if (!impl_) {
        return;
    }
    std::vector<Impl::Timer> due;
    auto& timers = impl_->timers;
    for (auto it = timers.begin(); it != timers.end();) {
        if (it->due <= now) {
            due.push_back(std::move(*it));
            it = timers.erase(it);
        } else {
            ++it;
        }
    }
    std::sort(due.begin(), due.end(), [](auto& a, auto& b) { return std::tie(a.due, a.id) < std::tie(b.due, b.id); });
    for (auto& t : due) {
        safeCall(t.fn, errors_, "timer");
    }
}

}  // namespace g2d
