local util = require("util")

registerEvent("login", function(player)
    local logins = (player:getStorage("logins") or 0) + 1
    player:setStorage("logins", logins)
    print(player:getName() .. " logged in (login #" .. logins .. ") at " .. util.posToString(player:getPosition()))
    if logins == 1 then
        player:sendMessage("Tip: arrows/WASD to walk, click a monster or press Space to attack, E to use, Enter to chat.", MESSAGE_EVENT)
    end
end)

registerEvent("logout", function(player)
    print(player:getName() .. " logged out")
end)

registerEvent("move", function(player, from, to)
    player:setStorage("steps", (player:getStorage("steps") or 0) + 1)
end)

registerEvent("say", function(player, text)
    if text == "!pos" then
        player:sendMessage("Your position: " .. player:getMapId() .. " " .. util.posToString(player:getPosition()))
        return true
    elseif text == "!stats" then
        player:sendMessage(string.format("Level %d, %d experience, %d/%d health, %d kills.", player:getLevel(),
            player:getExperience(), player:getHealth(), player:getMaxHealth(), player:getStorage("kills") or 0))
        return true
    elseif text == "!steps" then
        player:sendMessage("You walked " .. (player:getStorage("steps") or 0) .. " steps.")
        return true
    end
    return false
end)

registerEvent("kill", function(player, monsterName, monsterId)
    local kills = (player:getStorage("kills") or 0) + 1
    player:setStorage("kills", kills)
    if kills % 10 == 0 then
        player:sendMessage("You have slain " .. kills .. " monsters!", MESSAGE_EVENT)
    end
end)

registerEvent("death", function(player, killerName)
    print(player:getName() .. " was killed by " .. killerName)
end)
