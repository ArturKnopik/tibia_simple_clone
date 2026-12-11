local monster = MonsterType("Goblin")

monster:register {
    outfit = "goblin",
    health = 60,
    stepMilliseconds = 600,
    attack = { min = 4, max = 14, interval = 2000 },
    armor = 2,
    defense = 5,
    experience = 35,
    viewRange = 6,
    corpse = "dead goblin",
}
