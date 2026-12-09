#include "Item/Inventory.h"

#include <gtest/gtest.h>

using namespace g2d;

namespace {

constexpr uint16_t COINS = 1, APPLES = 2, SWORD = 3;

ItemTypes makeTypes()
{
	ItemTypes types;
	ItemType coins;
	coins.id = COINS;
	coins.stackable = true;
	coins.maxStack = DEFAULT_MAX_STACK;
	types.add(coins);
	ItemType apples = coins;
	apples.id = APPLES;
	apples.maxStack = 20;
	types.add(apples);
	ItemType sword;
	sword.id = SWORD;
	types.add(sword);
	return types;
}

} // namespace

TEST(Inventory, AddFillsStacksBeforeFreeSlotsAndReportsOverflow)
{
	const auto types = makeTypes();
	Inventory inventory(3);
	EXPECT_EQ(inventory.add(Item(COINS, 60), types), 0);
	EXPECT_EQ(inventory.add(Item(COINS, 60), types), 0); // 100 + 20
	ASSERT_TRUE(inventory.slot(0) && inventory.slot(1));
	EXPECT_EQ(inventory.slot(0)->count, 100);
	EXPECT_EQ(inventory.slot(1)->count, 20);
	EXPECT_EQ(inventory.add(Item(SWORD), types), 0);
	EXPECT_EQ(inventory.add(Item(SWORD), types), 1);      // full
	EXPECT_EQ(inventory.add(Item(COINS, 90), types), 10); // only the second stack has room (80)
}

TEST(Inventory, MoveSplitsMergesAndSwaps)
{
	const auto types = makeTypes();
	Inventory inventory(4);
	inventory.setSlot(0, Item(APPLES, 15));
	inventory.setSlot(2, Item(SWORD));

	EXPECT_EQ(inventory.move(0, 1, 5, types), InventoryMove::Split);
	EXPECT_EQ(inventory.slot(0)->count, 10);
	EXPECT_EQ(inventory.slot(1)->count, 5);

	EXPECT_EQ(inventory.move(1, 0, 0, types), InventoryMove::Merged); // 0 = whole stack
	EXPECT_EQ(inventory.slot(0)->count, 15);
	EXPECT_FALSE(inventory.slot(1));

	inventory.setSlot(1, Item(APPLES, 18));
	EXPECT_EQ(inventory.move(0, 1, 0, types), InventoryMove::Merged); // only 2 fit (max 20)
	EXPECT_EQ(inventory.slot(1)->count, 20);
	EXPECT_EQ(inventory.slot(0)->count, 13);
	EXPECT_EQ(inventory.move(0, 1, 0, types), InventoryMove::Failed); // target full

	EXPECT_EQ(inventory.move(0, 2, 0, types), InventoryMove::Swapped);
	EXPECT_EQ(inventory.slot(0)->typeId, SWORD);
	EXPECT_EQ(inventory.slot(2)->typeId, APPLES);
	EXPECT_EQ(inventory.move(2, 0, 3, types), InventoryMove::Failed); // part of a stack cannot swap

	EXPECT_EQ(inventory.move(0, 3, 0, types), InventoryMove::Moved);
	EXPECT_FALSE(inventory.slot(0));
	EXPECT_EQ(inventory.move(0, 3, 0, types), InventoryMove::Failed); // empty source
	EXPECT_EQ(inventory.move(3, 3, 0, types), InventoryMove::Failed); // same slot
}

TEST(Inventory, TakeAndCapacity)
{
	const auto types = makeTypes();
	Inventory inventory(2);
	inventory.setSlot(0, Item(COINS, 30));
	EXPECT_EQ(inventory.capacityOf(0, Item(COINS, 100), types), 70);
	EXPECT_EQ(inventory.capacityOf(0, Item(APPLES, 1), types), 0);
	EXPECT_EQ(inventory.capacityOf(1, Item(SWORD), types), 1);
	auto taken = inventory.take(0, 40);
	ASSERT_TRUE(taken);
	EXPECT_EQ(taken->count, 30);
	EXPECT_FALSE(inventory.slot(0));
	EXPECT_FALSE(inventory.take(0, 1));
}
