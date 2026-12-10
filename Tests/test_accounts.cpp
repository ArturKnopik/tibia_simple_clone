#include "Accounts.h"

#include <gtest/gtest.h>

using namespace g2d;

TEST(Accounts, ParseValidateAndAuthenticate)
{
	AccountStore store;
	auto result = store.parse(
	    "# comment\n"
	    "a@x.com|Secret123|Alpha\n"
	    "broken line\n"
	    "b@x.com||Beta\n"                // empty password
	    "A@X.com|Secret123|Gamma\n"      // duplicate login (case-insensitive)
	    "c@x.com|Secret123|Bad/Name\n"); // invalid name
	ASSERT_TRUE(result.ok);
	EXPECT_EQ(store.size(), 1u);
	EXPECT_EQ(result.warnings.size(), 4u);
	auto account = store.authenticate("A@x.com", "Secret123");
	ASSERT_TRUE(account);
	EXPECT_EQ(account->characterName, "Alpha");
	EXPECT_FALSE(store.authenticate("a@x.com", "wrong"));
	EXPECT_FALSE(store.authenticate("a@x.com", "secret123")); // password is case-sensitive
	EXPECT_FALSE(store.authenticate("nobody@x.com", "Secret123"));
}

TEST(Accounts, AnyLoginIsAllowed)
{
	AccountStore store;
	auto result = store.parse(
	    "a|a|Knight\n"
	    "Gracz Jeden|haslo|Mage\n"
	    "zażółć|x|Ranger\n"
	    "12345|p|Archer\n");
	ASSERT_TRUE(result.ok);
	EXPECT_TRUE(result.warnings.empty()) << result.warnings.front();
	EXPECT_EQ(store.size(), 4u);
	EXPECT_TRUE(store.authenticate("a", "a"));
	EXPECT_TRUE(store.authenticate("A", "a")); // login is case-insensitive
	EXPECT_TRUE(store.authenticate("gracz jeden", "haslo"));
	EXPECT_TRUE(store.authenticate("zażółć", "x"));
	EXPECT_TRUE(store.authenticate("12345", "p"));
}

TEST(Accounts, LoginRules)
{
	EXPECT_TRUE(AccountStore::isValidLogin("a"));
	EXPECT_TRUE(AccountStore::isValidLogin("user@example.com"));
	EXPECT_TRUE(AccountStore::isValidLogin("with space"));
	EXPECT_FALSE(AccountStore::isValidLogin(""));
	EXPECT_FALSE(AccountStore::isValidLogin("pipe|name")); // field separator of accounts.txt
	EXPECT_FALSE(AccountStore::isValidLogin("tab\tname")); // control character
	EXPECT_FALSE(AccountStore::isValidLogin(" padded"));   // surrounding spaces
	EXPECT_FALSE(AccountStore::isValidLogin(std::string(255, 'x')));
}

TEST(Accounts, MissingFile)
{
	AccountStore store;
	auto result = store.load("does/not/exist.txt");
	EXPECT_FALSE(result.ok);
}
