-- Item action scripts, bound by the action id set in the map editor.

local sign = Action()

function sign.onUse(player, item, position)
    player:sendMessage("Welcome to Aldwyn! The tower is east, the road east leads into the forest, a cave lies south.",
    ESSAGE_EVENT)
end

sign:aid(1001)
sign:register()

local towerChest = Action()

function towerChest.onUse(player, item, position)
    if (player:getStorage("tower_chest") or 0) == 0 then
        player:setStorage("tower_chest", 1)
        player:addItem("leather helmet", 1)
        player:sendMessage("You found an old leather helmet in the chest.", MESSAGE_EVENT)
        Game.sendEffect(position, EFFECT_HEARTS)
    else
        player:sendMessage("The chest is empty.")
    end
end

towerChest:aid(2001)
towerChest:register()

local cobwebs = Action()

function cobwebs.onUse(player, item, position)
    player:sendMessage("Cobwebs and dust. Nothing here.")
end

cobwebs:aid(2002)
cobwebs:register()

-- Quest item for Elda's quest (see world/npcs.lua)
local mugChest = Action()

function mugChest.onUse(player, item, position)
    local questState = player:getStorage("quest_mug") or 0
    if questState == 1 then
        player:setStorage("quest_mug", 2)
        player:sendMessage("You found Elda's lost mug! Bring it back to her.", MESSAGE_EVENT)
        Game.sendEffect(position, EFFECT_HEARTS)
    elseif questState >= 2 then
        player:sendMessage("The chest is empty.")
    else
        player:sendMessage("A heavy, locked chest.")
    end
end

mugChest:aid(3001)
mugChest:register()
