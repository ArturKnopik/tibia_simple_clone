local monster = MonsterType("Wolf")

monster:register {
    outfit = "wolf",
    health = 45,
    stepMilliseconds = 450,
    attack = { min = 3, max = 12, interval = 1800 },
    armor = 1,
    defense = 5,
    experience = 25,
    viewRange = 6,
    corpse = "dead wolf",
}
