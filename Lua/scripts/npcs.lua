local util = require("util")

local DIRS = {DIRECTION_NORTH, DIRECTION_EAST, DIRECTION_SOUTH, DIRECTION_WEST}

local function wander(npc)
    local d = npc:data()
    d.ticks = (d.ticks or 0) + 1
    if d.ticks % 2 == 0 then
        npc:move(DIRS[math.random(1, 4)])
    end
end

Game.createNpc{
    name = "Guard Bram",
    outfit = 3,
    map = "town",
    pos = {x = 18, y = 13, z = 7},
    radius = 3,
    onThink = wander,
    onHear = function(npc, player, text)
        local t = text:lower()
        if t == "hi" or t == "hello" then
            npc:say("Greetings, " .. player:getName() .. ". Stay out of trouble.")
        elseif t:find("job") then
            npc:say("I guard the road of Aldwyn.")
        end
    end
}

-- Simple quest: find the lost mug in the Whispering Forest (chest with actionId 3001).
Game.createNpc{
    name = "Elda",
    outfit = 2,
    map = "town",
    pos = {x = 9, y = 7, z = 7},
    radius = 1,
    onThink = function(npc)
        local d = npc:data()
        d.ticks = (d.ticks or 0) + 1
        if d.ticks % 5 == 0 then npc:move(DIRS[math.random(1, 4)]) end
    end,
    onHear = function(npc, player, text)
        local t = text:lower()
        local q = player:getStorage("quest_mug") or 0
        if t == "hi" or t == "hello" then
            if q == 0 then
                npc:say("Hello " .. player:getName() .. "! I lost my favourite mug in the forest. Can you find it? Say 'yes'.")
            elseif q == 1 then
                npc:say("Did you find my mug? It must be in a chest east in the Whispering Forest.")
            elseif q == 2 then
                npc:say("You found it! Say 'reward' and it's yours.")
            else
                npc:say("Thank you again, dear.")
            end
        elseif t == "yes" and q == 0 then
            player:setStorage("quest_mug", 1)
            npc:say("Wonderful! Take the portal east of town.")
        elseif t == "reward" and q == 2 then
            player:setStorage("quest_mug", 3)
            npc:say("Here, have this mug of fresh cider!")
            Game.createItem(player:getMapId(), player:getPosition(), 63, 1)
            Game.sendEffect(player:getMapId(), player:getPosition(), EFFECT_HEARTS)
            player:sendMessage("Quest completed: The Lost Mug.", MESSAGE_EVENT)
        end
    end
}
