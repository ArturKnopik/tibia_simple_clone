-- Server configuration. Plain Lua assignments; paths are relative to the data root (the project / deploy folder).

bindAddress = "127.0.0.1"
port = 7171

-- files
accountsFile = "Data/accounts.txt"
playersDirectory = "Data/players"         -- one Lua file per character
itemsFile = "Data/items.json"        -- item appearance (asset); item attributes are set in Lua/items
assetsFile = "Data/assets.json"      -- outfits, magic effects, missiles (asset)
map = "Maps/world.json"              -- the one world map
luaDirectory = "Lua"

-- game
spawnMonsters = true
playerStepMilliseconds = 300
monsterLeashDistance = 50            -- monsters chasing further than this from their spawn are teleported back
chunkUnloadDelaySeconds = 60

-- connections
allowInsecureRemote = false
idleTimeoutSeconds = 120
maxPlayers = 500
maxLoginAttempts = 3

-- items a new character starts with
starterItems = {
    {id = 64, count = 50},  -- gold coins
    {id = 65, count = 5},   -- apples
    {id = 66, count = 3},   -- health potions
    {id = 67},              -- short sword
    {id = 68},              -- wooden shield
    {id = 70},              -- leather armor
}

-- magic effects (names from Data/assets.json) the engine shows for its own events
effects = {
    login = "teleport",
    logout = "puff",
    teleportFrom = "puff",
    teleportTo = "teleport",
    hit = "blood",
    block = "block",
    death = "puff",
    levelUp = "hearts",
}
