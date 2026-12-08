local util = require("util")

-- Called before every transition (stairs, ladders, teleports, map changes). Return false to block it.
function onTransition(player, transition)
    print(string.format("%s uses %s %s -> %s %s", player:getName(), transition.type,
        util.posToString(transition.from), transition.map ~= "" and transition.map or player:getMapId(),
        util.posToString(transition.dest)))
    return true
end

registerEvent("enterMap", function(player, mapId)
    print(player:getName() .. " entered map " .. mapId)
end)
