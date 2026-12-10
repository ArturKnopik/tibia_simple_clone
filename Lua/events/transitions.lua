local util = require("util")

-- Asked before every transition (stairs, ladders, teleports). Return false to block it.
local transitions = EventCallback()

function transitions.onTransition(player, transition)
    print(string.format("%s uses %s %s -> %s", player:getName(), transition.type,
        util.positionToString(transition.from), util.positionToString(transition.destination)))
    return true
end

transitions:register()
