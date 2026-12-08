#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

struct Account {
    std::string email;         // normalized to lower case
    std::string passwordHash;  // "$argon2id$..." or "plain:..." (dev mode only)
    std::string characterName;
    uint16_t outfit = 0;
};

// Temporary TXT-backed account store: "email|passwordHash|characterName[|outfit]" per line.
// Interface kept narrow so it can later be replaced by SQLite/PostgreSQL.
class AccountStore {
public:
    struct LoadResult {
        bool ok = false;
        std::string error;
        std::vector<std::string> warnings;
    };
    LoadResult load(const std::filesystem::path& file, bool allowPlain);
    LoadResult parse(const std::string& text, bool allowPlain);

    // Thread-safe (read-only after load). Returns the account when credentials are valid.
    // Always performs a hash verification to avoid leaking which part was wrong via timing.
    std::optional<Account> authenticate(const std::string& email, const std::string& password) const;

    size_t size() const { return accounts_.size(); }

    static bool initCrypto();
    static std::string hashPassword(const std::string& password);  // Argon2id (libsodium)
    static bool isValidEmail(const std::string& email);
    static bool isValidCharacterName(const std::string& name);
    static std::string normalizeEmail(std::string email);

private:
    std::unordered_map<std::string, Account> accounts_;
    std::string dummyHash_;
    bool allowPlain_ = false;
};

}  // namespace g2d
