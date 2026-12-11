-- Named regions of the world map: a message when a player walks from one into another.
-- The Whispering Forest starts at the town's east tree line (x >= 48, see tools/gen_maps.py).
local REGIONS = {
    { name = "forest", minX = 48, minY = 0, maxX = 79, maxY = 31, message = "The trees whisper as you enter the forest.", type = MESSAGE_EVENT },
    { name = "town",   minX = 0,  minY = 0, maxX = 47, maxY = 39, message = "You are in the Town of Aldwyn.",             type = MESSAGE_STATUS },
}

local function regionAt(position)
    for _, region in ipairs(REGIONS) do
        if position.x >= region.minX and position.x <= region.maxX and position.y >= region.minY and position.y <= region.maxY then
            return region
        end
    end
    return nil
end

local regions = CreatureEvent("Regions")

function regions.onMove(player, from, to)
    local before, after = regionAt(from), regionAt(to)
    if after and after ~= before then
        player:sendMessage(after.message, after.type)
    end
end

regions:register()

-- the move event above only runs for players that registered it
local login = CreatureEvent("RegionsLogin")

function login.onLogin(player)
    player:registerEvent("Regions")
end

login:register()
