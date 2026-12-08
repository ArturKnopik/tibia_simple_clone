-- Item action scripts, bound by actionId set in the map editor.

registerAction{
    actionId = 1001,
    onUse = function(player, pos, itemId)
        player:sendMessage("Welcome to Aldwyn! The tower is east, the forest portal far east, a cave lies south.", MESSAGE_EVENT)
        return true
    end
}

registerAction{
    actionId = 2001,
    onUse = function(player, pos)
        if (player:getStorage("tower_chest") or 0) == 0 then
            player:setStorage("tower_chest", 1)
            player:sendMessage("You found an old map in the chest.", MESSAGE_EVENT)
            Game.sendEffect(player:getMapId(), pos, EFFECT_HEARTS)
        else
            player:sendMessage("The chest is empty.")
        end
        return true
    end
}

registerAction{
    actionId = 2002,
    onUse = function(player, pos)
        player:sendMessage("Cobwebs and dust. Nothing here.")
        return true
    end
}

-- Quest item for Elda's quest (see npcs.lua)
registerAction{
    actionId = 3001,
    onUse = function(player, pos)
        local q = player:getStorage("quest_mug") or 0
        if q == 1 then
            player:setStorage("quest_mug", 2)
            player:sendMessage("You found Elda's lost mug! Bring it back to her.", MESSAGE_EVENT)
            Game.sendEffect(player:getMapId(), pos, EFFECT_HEARTS)
        elseif q >= 2 then
            player:sendMessage("The chest is empty.")
        else
            player:sendMessage("A heavy, locked chest.")
        end
        return true
    end
}
