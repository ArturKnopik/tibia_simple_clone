-- Named regions of the world map: a message when a player walks from one into another.
-- The Whispering Forest starts at the town's east tree line (x >= 48, see tools/gen_maps.py).
local REGIONS = {
    {name = "forest", x1 = 48, y1 = 0, x2 = 79, y2 = 31, message = "The trees whisper as you enter the forest.", type = MESSAGE_EVENT},
    {name = "town", x1 = 0, y1 = 0, x2 = 47, y2 = 39, message = "You are in the Town of Aldwyn.", type = MESSAGE_STATUS},
}

local function regionAt(pos)
    for _, r in ipairs(REGIONS) do
        if pos.x >= r.x1 and pos.x <= r.x2 and pos.y >= r.y1 and pos.y <= r.y2 then
            return r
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
