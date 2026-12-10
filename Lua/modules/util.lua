-- Shared helpers: local util = require("util")
local util = {}

function util.positionToString(position)
    if not position then return "(nil)" end
    return string.format("(%d,%d,%d)", position.x, position.y, position.z)
end

function util.samePosition(first, second)
    return first.x == second.x and first.y == second.y and first.z == second.z
end

function util.distance(first, second)
    return math.max(math.abs(first.x - second.x), math.abs(first.y - second.y))
end

return util
