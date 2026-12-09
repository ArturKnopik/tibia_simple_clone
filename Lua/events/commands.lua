local util = require("util")

local pos = TalkAction("!pos")

function pos.onSay(player, words, param)
    player:sendMessage("Your position: " .. util.posToString(player:getPosition()))
end

pos:register()

local stats = TalkAction("!stats")

function stats.onSay(player, words, param)
    local bonus = player:getEquipmentBonus()
    player:sendMessage(string.format("Level %d, %d experience, %d/%d health, %d kills.", player:getLevel(),
        player:getExperience(), player:getHealth(), player:getMaxHealth(), player:getStorage("kills") or 0))
    player:sendMessage(string.format("Equipment: attack %+d, defense %+d%%, armor %+d, health %+d, speed %+d%%.",
        bonus.attack, bonus.defense, bonus.armor, bonus.maxHealth, bonus.speed))
end

stats:register()

local steps = TalkAction("!steps")

function steps.onSay(player, words, param)
    player:sendMessage("You walked " .. (player:getStorage("steps") or 0) .. " steps.")
end

steps:register()
