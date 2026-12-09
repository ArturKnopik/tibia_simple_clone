-- Food and potions: used from the inventory (right click) or from the ground.

local HEALING = {
    ["apple"] = 10,
    ["health potion"] = 40,
}

-- Removes one of the used item from wherever it is.
local function consume(player, item, position)
    if item.slot then
        return player:removeInventoryItem(item.slot, 1)
    end
    return position ~= nil and Game.removeItem(position, item.id, 1)
end

local heal = Action()

function heal.onUse(player, item, position)
    if player:getHealth() >= player:getMaxHealth() then
        player:sendMessage("You are already at full health.")
        return true
    end
    if consume(player, item, position) then
        Game.sendEffect(player:getPosition(), EFFECT_HEARTS)
        player:addHealth(HEALING[item.name])
    end
    return true
end

for name in pairs(HEALING) do
    heal:id(Engine.itemId(name))
end
heal:register()
