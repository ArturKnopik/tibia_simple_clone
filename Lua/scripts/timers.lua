-- A sparkle on the town teleport pad every 3 seconds.
local sparkle = GlobalEvent("TeleportSparkle")
sparkle:interval(3000)

function sparkle.onThink(interval)
    Game.sendEffect({ x = 16, y = 10, z = 7 }, EFFECT_TELEPORT)
    Game.sendDistanceEffect({ x = 16, y = 10, z = 7 }, { x = 10, y = 16, z = 7 }, MISSILE_FIREBALL)
end

sparkle:register()
