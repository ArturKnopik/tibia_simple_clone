local monster = MonsterType("Stray Dog")

monster:register {
    outfit = "wolf",
    health = 30,
    stepMilliseconds = 400,
    attack = { min = 1, max = 3, interval = 2000 },
    armor = 0,
    experience = 10,
    viewRange = 4,
    corpse = "dead wolf",
    passive = true, -- only fights back
}
