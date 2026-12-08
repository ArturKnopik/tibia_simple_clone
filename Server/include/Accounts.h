#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

struct Account {
    std::string login;     // any text without "|" or control characters; case-insensitive (stored lower case)
    std::string password;  // stored and compared as plain text
    std::string characterName;
    uint16_t outfit = 0;
};

// Temporary TXT-backed account store: "login|password|characterName[|outfit]" per line.
// Interface kept narrow so it can later be replaced by SQLite/PostgreSQL.
class AccountStore {
public:
    struct LoadResult {
        bool ok = false;
        std::string error;
        std::vector<std::string> warnings;
    };
    LoadResult load(const std::filesystem::path& file);
    LoadResult parse(const std::string& text);

    // Thread-safe (read-only after load). Returns the account when credentials are valid.
    std::optional<Account> authenticate(const std::string& login, const std::string& password) const;

    size_t size() const { return accounts_.size(); }

    static bool isValidLogin(const std::string& login);
    static bool isValidCharacterName(const std::string& name);
    static std::string normalizeLogin(std::string login);

private:
    std::unordered_map<std::string, Account> accounts_;
};

}  // namespace g2d
