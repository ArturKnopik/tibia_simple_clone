-- Shared helpers: local util = require("util")
local util = {}

function util.posToString(p)
    if not p then return "(nil)" end
    return string.format("(%d,%d,%d)", p.x, p.y, p.z)
end

function util.samePos(a, b)
    return a.x == b.x and a.y == b.y and a.z == b.z
end

function util.distance(a, b)
    return math.max(math.abs(a.x - b.x), math.abs(a.y - b.y))
end

return util
