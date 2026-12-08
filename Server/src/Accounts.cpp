#include "Accounts.h"

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_set>

#include "Core/Log.h"

namespace g2d {

std::string AccountStore::normalizeLogin(std::string login) {
    std::transform(login.begin(), login.end(), login.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return login;
}

// Any login is allowed except what would break the accounts file or the log: "|" (field separator),
// control characters and surrounding spaces. Max 254 bytes (protocol limit).
bool AccountStore::isValidLogin(const std::string& login) {
    if (login.empty() || login.size() > 254 || login.front() == ' ' || login.back() == ' ') {
        return false;
    }
    for (unsigned char c : login) {
        if (c < 32 || c == 127 || c == '|') {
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

AccountStore::LoadResult AccountStore::load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return {false, "accounts file not found: " + file.string(), {}};
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return parse(ss.str());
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

// Parses login|password|characterName[|outfit]; returns a problem description on failure.
std::optional<std::string> parseAccount(const std::vector<std::string>& f, Account& a) {
    if (f.size() < 3 || f.size() > 4) {
        return "expected login|password|characterName[|outfit]";
    }
    a = Account{AccountStore::normalizeLogin(f[0]), f[1], f[2], 0};
    if (!AccountStore::isValidLogin(a.login)) {
        return "invalid login";
    }
    if (!AccountStore::isValidCharacterName(a.characterName)) {
        return "invalid character name";
    }
    if (a.password.empty()) {
        return "empty password";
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

AccountStore::LoadResult AccountStore::parse(const std::string& text) {
    LoadResult r;
    accounts_.clear();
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
        auto problem = parseAccount(splitFields(line), a);
        if (!problem && accounts_.count(a.login)) {
            problem = "duplicate login";
        }
        if (!problem && names.count(a.characterName)) {
            problem = "duplicate character name";
        }
        if (problem) {
            r.warnings.push_back("line " + std::to_string(lineNo) + ": " + *problem);
            continue;
        }
        names.insert(a.characterName);
        accounts_[a.login] = std::move(a);
    }
    r.ok = true;
    return r;
}

std::optional<Account> AccountStore::authenticate(const std::string& login, const std::string& password) const {
    auto it = accounts_.find(normalizeLogin(login));
    if (it == accounts_.end() || it->second.password != password) {
        return std::nullopt;
    }
    return it->second;
}

}  // namespace g2d
