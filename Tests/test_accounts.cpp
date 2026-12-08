#include <gtest/gtest.h>

#include "Accounts.h"

using namespace g2d;

TEST(Accounts, ParseValidateAndAuthenticate) {
    ASSERT_TRUE(AccountStore::initCrypto());
    const std::string hash = AccountStore::hashPassword("Secret123");
    ASSERT_EQ(hash.rfind("$argon2id$", 0), 0u);
    AccountStore s;
    auto r = s.parse(
        "# comment\n"
        "a@x.com|" +
            hash +
            "|Alpha\n"
            "broken line\n"
            "b@x.com|plain:pw|Beta\n"  // rejected: plain disabled
            "A@X.com|" +
            hash +
            "|Gamma\n"  // duplicate email (case-insensitive)
            "c@x.com|" +
            hash + "|Bad/Name\n",  // invalid name
        false);
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(s.size(), 1u);
    EXPECT_EQ(r.warnings.size(), 4u);
    auto a = s.authenticate("A@x.com", "Secret123");
    ASSERT_TRUE(a);
    EXPECT_EQ(a->characterName, "Alpha");
    EXPECT_FALSE(s.authenticate("a@x.com", "wrong"));
    EXPECT_FALSE(s.authenticate("nobody@x.com", "Secret123"));
}

TEST(Accounts, PlainPasswordsOnlyInDevMode) {
    AccountStore s;
    s.parse("d@x.com|plain:devpass|Dev\n", true);
    EXPECT_TRUE(s.authenticate("d@x.com", "devpass"));
    EXPECT_FALSE(s.authenticate("d@x.com", "devpas"));
}

TEST(Accounts, MissingFile) {
    AccountStore s;
    auto r = s.load("does/not/exist.txt", false);
    EXPECT_FALSE(r.ok);
}
