#include "Accounts.h"

#include <sodium.h>

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_set>

#include "Core/Log.h"

namespace g2d {

bool AccountStore::initCrypto() {
    return sodium_init() >= 0;
}

std::string AccountStore::hashPassword(const std::string& password) {
    char out[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str(out, password.data(), password.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE) !=
        0) {
        return {};
    }
    return out;
}

std::string AccountStore::normalizeEmail(std::string email) {
    std::transform(email.begin(), email.end(), email.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return email;
}

bool AccountStore::isValidEmail(const std::string& email) {
    if (email.size() < 3 || email.size() > 254) {
        return false;
    }
    const auto at = email.find('@');
    if (at == std::string::npos || at == 0 || at != email.rfind('@') || at + 1 >= email.size()) {
        return false;
    }
    for (unsigned char c : email) {
        if (c <= 32 || c >= 127 || c == '|') {
            return false;
        }
    }
    return true;
}

bool AccountStore::isValidCharacterName(const std::string& name) {
    if (name.size() < 2 || name.size() > 24) {
        return false;
    }
    for (unsigned char c : name) {
        if (!std::isalnum(c) && c != ' ' && c != '_') {
            return false;
        }
    }
    return true;
}

static std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) {
        return {};
    }
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

AccountStore::LoadResult AccountStore::load(const std::filesystem::path& file, bool allowPlain) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return {false, "accounts file not found: " + file.string(), {}};
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return parse(ss.str(), allowPlain);
}

namespace {

std::vector<std::string> splitFields(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream ls(line);
    for (std::string part; std::getline(ls, part, '|');) {
        fields.push_back(trim(part));
    }
    return fields;
}

// Accepts $argon2id$ hashes, and "plain:" passwords only in dev mode.
std::optional<std::string> passwordProblem(const std::string& hash, bool allowPlain) {
    const bool isArgon = hash.rfind("$argon2id$", 0) == 0;
    const bool isPlain = hash.rfind("plain:", 0) == 0;
    if (isArgon || (isPlain && allowPlain)) {
        return std::nullopt;
    }
    return isPlain ? "plain-text password rejected (allowPlainPasswords is off)" : "password must be an $argon2id$ hash";
}

// Parses email|passwordHash|characterName[|outfit]; returns a problem description on failure.
std::optional<std::string> parseAccount(const std::vector<std::string>& f, bool allowPlain, Account& a) {
    if (f.size() < 3 || f.size() > 4) {
        return "expected email|passwordHash|characterName[|outfit]";
    }
    a = Account{AccountStore::normalizeEmail(f[0]), f[1], f[2], 0};
    if (!AccountStore::isValidEmail(a.email)) {
        return "invalid email";
    }
    if (!AccountStore::isValidCharacterName(a.characterName)) {
        return "invalid character name";
    }
    if (auto problem = passwordProblem(a.passwordHash, allowPlain)) {
        return problem;
    }
    if (f.size() == 4) {
        try {
            a.outfit = static_cast<uint16_t>(std::stoi(f[3]));
        } catch (...) {
            return "invalid outfit";
        }
    }
    return std::nullopt;
}

}  // namespace

AccountStore::LoadResult AccountStore::parse(const std::string& text, bool allowPlain) {
    LoadResult r;
    accounts_.clear();
    allowPlain_ = allowPlain;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    std::unordered_set<std::string> names;
    while (std::getline(in, line)) {
        ++lineNo;
        line = trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }
        Account a;
        auto problem = parseAccount(splitFields(line), allowPlain, a);
        if (!problem && accounts_.count(a.email)) {
            problem = "duplicate email";
        }
        if (!problem && names.count(a.characterName)) {
            problem = "duplicate character name";
        }
        if (problem) {
            r.warnings.push_back("line " + std::to_string(lineNo) + ": " + *problem);
            continue;
        }
        names.insert(a.characterName);
        accounts_[a.email] = std::move(a);
    }
    if (dummyHash_.empty()) {
        dummyHash_ = hashPassword("dummy-password-for-timing");
    }
    r.ok = true;
    return r;
}

std::optional<Account> AccountStore::authenticate(const std::string& emailIn, const std::string& password) const {
    const std::string email = normalizeEmail(emailIn);
    auto it = accounts_.find(email);
    if (it == accounts_.end()) {
        // constant-ish time: verify against a dummy hash
        (void)crypto_pwhash_str_verify(dummyHash_.c_str(), password.data(), password.size());
        return std::nullopt;
    }
    const Account& a = it->second;
    if (a.passwordHash.rfind("plain:", 0) == 0) {
        if (!allowPlain_) {
            return std::nullopt;
        }
        const std::string expected = a.passwordHash.substr(6);
        if (expected.size() == password.size() && sodium_memcmp(expected.data(), password.data(), password.size()) == 0) {
            return a;
        }
        return std::nullopt;
    }
    if (crypto_pwhash_str_verify(a.passwordHash.c_str(), password.data(), password.size()) == 0) {
        return a;
    }
    return std::nullopt;
}

}  // namespace g2d
