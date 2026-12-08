#include <gtest/gtest.h>

#include "Accounts.h"

using namespace g2d;

TEST(Accounts, ParseValidateAndAuthenticate) {
    AccountStore s;
    auto r = s.parse(
        "# comment\n"
        "a@x.com|Secret123|Alpha\n"
        "broken line\n"
        "b@x.com||Beta\n"                 // empty password
        "A@X.com|Secret123|Gamma\n"       // duplicate login (case-insensitive)
        "c@x.com|Secret123|Bad/Name\n");  // invalid name
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(s.size(), 1u);
    EXPECT_EQ(r.warnings.size(), 4u);
    auto a = s.authenticate("A@x.com", "Secret123");
    ASSERT_TRUE(a);
    EXPECT_EQ(a->characterName, "Alpha");
    EXPECT_FALSE(s.authenticate("a@x.com", "wrong"));
    EXPECT_FALSE(s.authenticate("a@x.com", "secret123"));  // password is case-sensitive
    EXPECT_FALSE(s.authenticate("nobody@x.com", "Secret123"));
}

TEST(Accounts, AnyLoginIsAllowed) {
    AccountStore s;
    auto r = s.parse(
        "a|a|Knight\n"
        "Gracz Jeden|haslo|Mage\n"
        "zażółć|x|Ranger\n"
        "12345|p|Archer\n");
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.warnings.empty()) << r.warnings.front();
    EXPECT_EQ(s.size(), 4u);
    EXPECT_TRUE(s.authenticate("a", "a"));
    EXPECT_TRUE(s.authenticate("A", "a"));  // login is case-insensitive
    EXPECT_TRUE(s.authenticate("gracz jeden", "haslo"));
    EXPECT_TRUE(s.authenticate("zażółć", "x"));
    EXPECT_TRUE(s.authenticate("12345", "p"));
}

TEST(Accounts, LoginRules) {
    EXPECT_TRUE(AccountStore::isValidLogin("a"));
    EXPECT_TRUE(AccountStore::isValidLogin("user@example.com"));
    EXPECT_TRUE(AccountStore::isValidLogin("with space"));
    EXPECT_FALSE(AccountStore::isValidLogin(""));
    EXPECT_FALSE(AccountStore::isValidLogin("pipe|name"));    // field separator of accounts.txt
    EXPECT_FALSE(AccountStore::isValidLogin("tab\tname"));    // control character
    EXPECT_FALSE(AccountStore::isValidLogin(" padded"));      // surrounding spaces
    EXPECT_FALSE(AccountStore::isValidLogin(std::string(255, 'x')));
}

TEST(Accounts, MissingFile) {
    AccountStore s;
    auto r = s.load("does/not/exist.txt");
    EXPECT_FALSE(r.ok);
}
