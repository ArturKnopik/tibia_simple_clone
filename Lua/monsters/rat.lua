local monster = MonsterType("Rat")

monster:register {
    outfit = "rat",
    health = 20,
    stepMilliseconds = 700,
    attack = { min = 1, max = 6, interval = 2000 },
    armor = 0,
    experience = 8,
    viewRange = 5,
    corpse = "dead rat",
}
