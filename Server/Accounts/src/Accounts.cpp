#include "Accounts.h"

#include "Core/Log.h"

#include <algorithm>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_set>

namespace g2d {

std::string AccountStore::normalizeLogin(std::string login)
{
	std::transform(login.begin(), login.end(), login.begin(),
	               [](unsigned char character) { return char(std::tolower(character)); });
	return login;
}

// Any login is allowed except what would break the accounts file or the log: "|" (field separator),
// control characters and surrounding spaces. Max 254 bytes (protocol limit).
bool AccountStore::isValidLogin(const std::string& login)
{
	if (login.empty() || login.size() > 254 || login.front() == ' ' || login.back() == ' ') {
		return false;
	}
	for (unsigned char character : login) {
		if (character < 32 || character == 127 || character == '|') {
			return false;
		}
	}
	return true;
}

bool AccountStore::isValidCharacterName(const std::string& name)
{
	if (name.size() < 2 || name.size() > 24) {
		return false;
	}
	for (unsigned char character : name) {
		if (!std::isalnum(character) && character != ' ' && character != '_') {
			return false;
		}
	}
	return true;
}

static std::string trim(const std::string& text)
{
	const auto first = text.find_first_not_of(" \t\r\n");
	if (first == std::string::npos) {
		return {};
	}
	return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

AccountStore::LoadResult AccountStore::load(const std::filesystem::path& file)
{
	std::ifstream in(file, std::ios::binary);
	if (!in) {
		return {false, "accounts file not found: " + file.string(), {}};
	}
	std::stringstream stream;
	stream << in.rdbuf();
	return parse(stream.str());
}

namespace {

std::vector<std::string> splitFields(const std::string& line)
{
	std::vector<std::string> fields;
	std::stringstream lineStream(line);
	for (std::string part; std::getline(lineStream, part, '|');) {
		fields.push_back(trim(part));
	}
	return fields;
}

// Parses login|password|characterName[|outfit]; returns a problem description on failure.
std::optional<std::string> parseAccount(const std::vector<std::string>& fields, Account& account)
{
	if (fields.size() < 3 || fields.size() > 4) {
		return "expected login|password|characterName[|outfit]";
	}
	account = Account{AccountStore::normalizeLogin(fields[0]), fields[1], fields[2], 0};
	if (!AccountStore::isValidLogin(account.login)) {
		return "invalid login";
	}
	if (!AccountStore::isValidCharacterName(account.characterName)) {
		return "invalid character name";
	}
	if (account.password.empty()) {
		return "empty password";
	}
	if (fields.size() == 4) {
		try {
			account.outfit = static_cast<uint16_t>(std::stoi(fields[3]));
		} catch (...) {
			return "invalid outfit";
		}
	}
	return std::nullopt;
}

} // namespace

AccountStore::LoadResult AccountStore::parse(const std::string& text)
{
	LoadResult result;
	m_accounts.clear();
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
		Account account;
		auto problem = parseAccount(splitFields(line), account);
		if (!problem && m_accounts.count(account.login)) {
			problem = "duplicate login";
		}
		if (!problem && names.count(account.characterName)) {
			problem = "duplicate character name";
		}
		if (problem) {
			result.warnings.push_back("line " + std::to_string(lineNo) + ": " + *problem);
			continue;
		}
		names.insert(account.characterName);
		m_accounts[account.login] = std::move(account);
	}
	result.ok = true;
	return result;
}

std::optional<Account> AccountStore::authenticate(const std::string& login, const std::string& password) const
{
	auto found = m_accounts.find(normalizeLogin(login));
	if (found == m_accounts.end() || found->second.password != password) {
		return std::nullopt;
	}
	return found->second;
}

} // namespace g2d
