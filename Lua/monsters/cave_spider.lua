local monster = MonsterType("Cave Spider")

monster:register {
    outfit = "spider",
    health = 35,
    stepMilliseconds = 550,
    attack = { min = 3, max = 10, interval = 2200, range = 3, missile = "energy-bolt" },
    armor = 1,
    experience = 30,
    viewRange = 6,
    corpse = "dead spider",
}
