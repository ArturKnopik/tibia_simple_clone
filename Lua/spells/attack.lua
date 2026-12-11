-- Attack spells. The player casts them by saying the words in chat.
-- The area is a list of {dx, dy} offsets: relative to the caster when range = 0,
-- or relative to the current attack target when range > 0. Without an area the caster's tile is hit.

Spell("exori vis"):register{
    level = 1,
    mana = 10,
    cooldown = 2000,
    range = 4,
    minDamage = 8,
    maxDamage = 16,
    missile = "energy-bolt",
    effect = "blood",
    message = "Zzzzing!",
}

-- A small explosion around the current target.
local area = {}
for x = -1, 1 do
    for y = -1, 1 do
        table.insert(area, { x, y })
    end
end

Spell("exori flam"):register{
    level = 1,
    mana = 20,
    cooldown = 4000,
    range = 4,
    area = area,
    minDamage = 10,
    maxDamage = 20,
    missile = "fireball",
    effect = "puff",
    message = "Fwoosh!",
}

-- A large area around the caster.
local greaterArea = {}
for x = -2, 2 do
    for y = -2, 2 do
        table.insert(greaterArea, { x, y })
    end
end

Spell("exevo gran mas vis"):register{
    level = 2,
    mana = 40,
    cooldown = 6000,
    area = greaterArea,
    minDamage = 15,
    maxDamage = 30,
    effect = "puff",
    message = "The air crackles with energy!",
}
