-- Script objects. Every script defines what it adds with one of these and calls :register().
-- They wrap the low-level Engine.* functions of the server (Server/src/ScriptEngine.cpp).
--
--   ItemType(idOrName):register{slot = "body", armor = 3, ...}    item attributes (appearance stays in Data/items)
--   MonsterType(name):register{outfit = "rat", health = 20, ...}  monster definition
--   Spawn{center = pos, radius = 3, respawn = 30, monsters = {{name = "Rat", count = 2}, ...}}
--   CreatureEvent(name) with onLogin / onLogout / onMove / onThink / onHealthChange / onAdvance / onDeath / onKill.
--       Login and logout run for every player; the others only for creatures that registered the event:
--       creature:registerEvent(name) (any time, e.g. in onLogin) / creature:unregisterEvent(name).
--   GlobalEvent(name) with onStartup / onShutdown / onThink (ev:interval(ms))
--   TalkAction(words) with onSay(player, words, param); return false to let the text through as speech
--   Action() with onUse(player, item, position); ev:id(itemId...) / ev:aid(actionId...); return false = not handled
--   MoveEvent() with onStepIn(creature, item, position); ev:id(...) / ev:aid(...)
--   EventCallback() with any of
--       onLook(player, item, position, description) -> description
--       onMoveItem(player, item, count, fromLocation, toLocation) -> false cancels
--       onEquip(player, item, slot) / onDeEquip(player, item, slot) -> false refuses
--       onTargetCombat(attacker, target) -> false: no attack
--       onGainExperience(player, source, amount) -> amount
--       onTransition(player, transition) -> false blocks stairs / teleports / ladders

local function registerTyped(self, kind, value)
    self.keys = self.keys or {}
    table.insert(self.keys, {kind, value})
end

-- ------------------------------------------------------------------ data definitions

function ItemType(item)
    return {
        register = function(self, attributes)
            Engine.setItemAttributes(item, attributes)
        end
    }
end

function MonsterType(name)
    return {
        register = function(self, def)
            def.name = name
            Engine.registerMonsterType(def)
        end
    }
end

function Spawn(def)
    Engine.registerSpawn(def)
end

-- ------------------------------------------------------------------ events

local CREATURE_EVENT_HANDLERS = {
    onLogin = "login", onLogout = "logout", onMove = "move", onThink = "think",
    onHealthChange = "healthchange", onAdvance = "advance", onDeath = "death", onKill = "kill",
}

function CreatureEvent(name)
    local ev = {name = name}
    function ev:register()
        local any = false
        for handler, eventType in pairs(CREATURE_EVENT_HANDLERS) do
            if type(self[handler]) == "function" then
                Engine.registerCreatureEvent(self.name, eventType, self[handler])
                any = true
            end
        end
        assert(any, "CreatureEvent '" .. self.name .. "' has no handler")
    end
    return ev
end

function GlobalEvent(name)
    local ev = {name = name, intervalMs = 1000}
    function ev:interval(ms) self.intervalMs = ms end
    function ev:register()
        if self.onStartup then Engine.registerGlobalEvent(self.name, "startup", self.onStartup) end
        if self.onShutdown then Engine.registerGlobalEvent(self.name, "shutdown", self.onShutdown) end
        if self.onThink then Engine.registerGlobalEvent(self.name, "think", self.onThink, self.intervalMs) end
    end
    return ev
end

function TalkAction(...)
    local ev = {words = {...}}
    function ev:register()
        assert(self.onSay, "TalkAction without onSay")
        for _, words in ipairs(self.words) do
            Engine.registerTalkAction(words, self.onSay)
        end
    end
    return ev
end

local function keyedEvent(handlerName, registerFn)
    local ev = {}
    function ev:id(...) for _, v in ipairs({...}) do registerTyped(self, "id", v) end end
    function ev:aid(...) for _, v in ipairs({...}) do registerTyped(self, "aid", v) end end
    function ev:register()
        assert(self[handlerName], "missing " .. handlerName)
        assert(self.keys, "call :id() or :aid() before :register()")
        for _, key in ipairs(self.keys) do
            registerFn(key[1], key[2], self[handlerName])
        end
    end
    return ev
end

function Action()
    return keyedEvent("onUse", Engine.registerAction)
end

function MoveEvent()
    return keyedEvent("onStepIn", Engine.registerMoveEvent)
end

local CALLBACKS = {"onLook", "onMoveItem", "onEquip", "onDeEquip", "onTargetCombat", "onGainExperience", "onTransition"}

function EventCallback()
    local ev = {}
    function ev:register()
        local any = false
        for _, name in ipairs(CALLBACKS) do
            if type(self[name]) == "function" then
                Engine.registerCallback(name, self[name])
                any = true
            end
        end
        assert(any, "EventCallback without callbacks")
    end
    return ev
end
