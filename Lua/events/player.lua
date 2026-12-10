local util = require("util")

-- Login runs for every player; it registers the per-player events below.
local login = CreatureEvent("PlayerLogin")

function login.onLogin(player)
    local logins = (player:getStorage("logins") or 0) + 1
    player:setStorage("logins", logins)
    print(player:getName() .. " logged in (login #" .. logins .. ") at " .. util.positionToString(player:getPosition()))
    if logins == 1 then
        player:sendMessage("Tip: arrows/WASD to walk, right-click a monster or press Space to attack, right-click to use, " ..
            "drag items with the left button (also onto your equipment), I inventory, Enter to chat.", MESSAGE_EVENT)
    end
    player:registerEvent("PlayerSteps")
    player:registerEvent("PlayerKills")
    player:registerEvent("PlayerDeath")
    player:registerEvent("PlayerAdvance")
end

login:register()

local logout = CreatureEvent("PlayerLogout")

function logout.onLogout(player)
    print(player:getName() .. " logged out")
end

logout:register()

local steps = CreatureEvent("PlayerSteps")

function steps.onMove(player, from, to)
    player:setStorage("steps", (player:getStorage("steps") or 0) + 1)
end

steps:register()

local kills = CreatureEvent("PlayerKills")

function kills.onKill(player, target)
    local count = (player:getStorage("kills") or 0) + 1
    player:setStorage("kills", count)
    if count % 10 == 0 then
        player:sendMessage("You have slain " .. count .. " monsters!", MESSAGE_EVENT)
    end
end

kills:register()

local death = CreatureEvent("PlayerDeath")

function death.onDeath(player, killer)
    print(player:getName() .. " was killed by " .. (killer and killer:getName() or "something"))
end

death:register()

local advance = CreatureEvent("PlayerAdvance")

function advance.onAdvance(player, oldLevel, newLevel)
    if newLevel % 5 == 0 then
        Game.broadcast(player:getName() .. " reached level " .. newLevel .. "!")
    end
end

advance:register()
