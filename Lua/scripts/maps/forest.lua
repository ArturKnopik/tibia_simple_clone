local MAP = CURRENT_MAP

registerEvent("enterMap", function(player, mapId)
    if mapId == MAP then
        player:sendMessage("The trees whisper as you enter the forest.", MESSAGE_EVENT)
    end
end)
