-- Sample of a big monster: its outfit spans 2x2 tiles ("size": 64 in Data/assets/outfits.json). It still occupies a
-- single tile; the sprite stands on that tile and towers up/left over its neighbours.
local monster = MonsterType("Stone Golem")

monster:register {
    outfit = "golem",
    health = 300,
    stepMilliseconds = 750,
    attack = { min = 12, max = 30, interval = 2400 },
    armor = 6,
    defense = 10,
    experience = 150,
    viewRange = 5,
}
