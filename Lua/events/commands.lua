local util = require("util")

local positionCommand = TalkAction("!pos")

function positionCommand.onSay(player, words, parameter)
    player:sendMessage("Your position: " .. util.positionToString(player:getPosition()))
end

positionCommand:register()

local stats = TalkAction("!stats")

function stats.onSay(player, words, parameter)
    local bonus = player:getEquipmentBonus()
    player:sendMessage(string.format("Level %d, %d experience, %d/%d health, %d kills.", player:getLevel(),
        player:getExperience(), player:getHealth(), player:getMaxHealth(), player:getStorage("kills") or 0))
    player:sendMessage(string.format("Equipment: attack %+d, defense %+d%%, armor %+d, health %+d, speed %+d%%.",
        bonus.attack, bonus.defense, bonus.armor, bonus.maxHealth, bonus.speed))
end

stats:register()

local steps = TalkAction("!steps")

function steps.onSay(player, words, parameter)
    player:sendMessage("You walked " .. (player:getStorage("steps") or 0) .. " steps.")
end

steps:register()
