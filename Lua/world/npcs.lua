local util = require("util")

local DIRECTIONS = {DIRECTION_NORTH, DIRECTION_EAST, DIRECTION_SOUTH, DIRECTION_WEST}

local function wander(npc)
    local state = npc:data()
    state.ticks = (state.ticks or 0) + 1
    if state.ticks % 2 == 0 then
        npc:move(DIRECTIONS[math.random(1, 4)])
    end
end

Game.createNpc{
    name = "Guard Bram",
    outfit = "guard",
    position = {x = 18, y = 13, z = 7},
    radius = 3,
    onThink = wander,
    onHear = function(npc, player, text)
        local phrase = text:lower()
        if phrase == "hi" or phrase == "hello" then
            npc:say("Greetings, " .. player:getName() .. ". Stay out of trouble.")
        elseif phrase:find("job") then
            npc:say("I guard the road of Aldwyn.")
        end
    end
}

-- Simple quest: find the lost mug in the Whispering Forest (chest with action id 3001, see scripts/actions.lua).
Game.createNpc{
    name = "Elda",
    outfit = "ranger",
    position = {x = 9, y = 7, z = 7},
    radius = 1,
    onThink = function(npc)
        local state = npc:data()
        state.ticks = (state.ticks or 0) + 1
        if state.ticks % 5 == 0 then npc:move(DIRECTIONS[math.random(1, 4)]) end
    end,
    onHear = function(npc, player, text)
        local phrase = text:lower()
        local questState = player:getStorage("quest_mug") or 0
        if phrase == "hi" or phrase == "hello" then
            if questState == 0 then
                npc:say("Hello " .. player:getName() .. "! I lost my favourite mug in the forest. Can you find it? Say 'yes'.")
            elseif questState == 1 then
                npc:say("Did you find my mug? It must be in a chest east in the Whispering Forest.")
            elseif questState == 2 then
                npc:say("You found it! Say 'reward' and it's yours.")
            else
                npc:say("Thank you again, dear.")
            end
        elseif phrase == "yes" and questState == 0 then
            player:setStorage("quest_mug", 1)
            npc:say("Wonderful! Follow the road east of town into the forest.")
        elseif phrase == "reward" and questState == 2 then
            player:setStorage("quest_mug", 3)
            npc:say("Here, have this mug of fresh cider!")
            Game.createItem(player:getPosition(), 63, 1)
            Game.sendEffect(player:getPosition(), EFFECT_HEARTS)
            player:sendMessage("Quest completed: The Lost Mug.", MESSAGE_EVENT)
        end
    end
}
