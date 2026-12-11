-- Monster spawns. A spawn keeps `count` monsters of each listed type alive inside `radius` around `center`;
-- one missing monster comes back every `respawn` seconds. Monsters chase their target anywhere, but one that
-- gets further than monsterLeashDistance (Server/config/config.lua) from its spawn is teleported back.

Spawn{center = {x = 27, y = 30, z = 7}, radius = 3, respawn = 20, monsters = {
    {name = "Rat", count = 3},
}}

Spawn{center = {x = 16, y = 24, z = 8}, radius = 2, respawn = 40, monsters = {
    {name = "Cave Spider", count = 2},
}}

Spawn{center = {x = 11, y = 20, z = 8}, radius = 1, respawn = 60, monsters = {
    {name = "Skeleton", count = 1},
}}

Spawn{center = {x = 68, y = 8, z = 7}, radius = 4, respawn = 40, monsters = {
    {name = "Wolf", count = 2},
}}

-- a goblin camp guarded by a wolf
Spawn{center = {x = 70, y = 24, z = 7}, radius = 3, respawn = 45, monsters = {
    {name = "Goblin", count = 3},
    {name = "Wolf", count = 1},
}}

-- a lone stone golem in the northern meadow (sample of a 2x2 outfit)
Spawn{center = {x = 24, y = 4, z = 7}, radius = 2, respawn = 90, monsters = {
    {name = "Stone Golem", count = 1},
}}

Spawn{center = {x = 58, y = 25, z = 7}, radius = 3, respawn = 25, monsters = {
    {name = "Rat", count = 2},
    {name = "Stray Dog", count = 1},
}}

Spawn{center = {x = 27, y = 20, z = 8}, radius = 3, respawn = 30, monsters = {
    {name = "Stone Golem", count = 1},
}}
