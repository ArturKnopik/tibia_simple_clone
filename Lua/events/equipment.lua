-- Equipment rules on top of the item attributes (Lua/items/equipment.lua).
local equipment = EventCallback()

local MIN_LEVEL = {
    ["ring of vitality"] = 2,
}

function equipment.onEquip(player, item, slot)
    local level = MIN_LEVEL[item.name]
    if level and player:getLevel() < level then
        player:sendMessage("You need level " .. level .. " to wear the " .. item.name .. ".", MESSAGE_WARNING)
        return false
    end
    return true
end

function equipment.onLook(player, item, position, description)
    local level = MIN_LEVEL[item.name]
    if level then
        return description .. " Only for level " .. level .. " or higher."
    end
    return description
end

equipment:register()
