-- Equipment: where an item is worn and what it adds to the wearer. Item ids and looks are in Data/items/*.json.
-- Attributes: slot (head, necklace, body, weapon, shield, legs, feet, ring), attack, defense (block chance %),
-- armor (damage reduction), maxHealth, speed (walking speed %).

ItemType("short sword"):register { slot = "weapon", attack = 6 }
ItemType("wooden shield"):register { slot = "shield", defense = 10, armor = 1 }
ItemType("leather helmet"):register { slot = "head", armor = 1 }
ItemType("leather armor"):register { slot = "body", armor = 3 }
ItemType("leather legs"):register { slot = "legs", armor = 2 }
ItemType("leather boots"):register { slot = "feet", armor = 1, speed = 10 }
ItemType("ring of vitality"):register { slot = "ring", maxHealth = 50 }
