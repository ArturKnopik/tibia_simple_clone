-- Map script for "town" (CURRENT_MAP is set while this file loads).
local MAP = CURRENT_MAP

registerEvent("enterMap", function(player, mapId)
    if mapId == MAP then
        player:sendMessage("You are in the Town of Aldwyn.", MESSAGE_STATUS)
    end
end)
