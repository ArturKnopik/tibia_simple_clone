local monster = MonsterType("Skeleton")

monster:register {
    outfit = "skeleton",
    health = 80,
    stepMilliseconds = 650,
    attack = { min = 5, max = 16, interval = 2000 },
    armor = 3,
    defense = 10,
    experience = 50,
    viewRange = 6,
    corpse = "pile of bones",
}
