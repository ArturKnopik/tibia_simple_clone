-- Timed events: a sparkle on the town teleport pad every 3 seconds.
local function sparkle()
    Game.sendEffect("town", {x = 16, y = 10, z = 7}, EFFECT_TELEPORT)
    addEvent(3000, sparkle)
end
addEvent(3000, sparkle)
