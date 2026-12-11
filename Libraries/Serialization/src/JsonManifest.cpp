#include "Serialization/JsonManifest.h"

#include <fstream>
#include <set>
#include <sstream>

namespace g2d {

using json = nlohmann::json;

namespace {

bool readDocument(JsonDocument& document, std::string& error)
{
	std::ifstream in(document.path, std::ios::binary);
	if (!in) {
		error = "cannot open " + document.path.string();
		return false;
	}
	std::stringstream stream;
	stream << in.rdbuf();
	document.text = stream.str();
	document.json = json::parse(document.text, nullptr, false);
	if (document.json.is_discarded() || !document.json.is_object()) {
		error = "invalid JSON in " + document.path.string();
		return false;
	}
	return true;
}

// Sub-file paths are relative and must stay inside the main file's directory.
bool isSafeRelative(const std::filesystem::path& path)
{
	if (path.empty() || path.is_absolute() || path.has_root_name()) {
		return false;
	}
	for (const auto& part : path) {
		if (part == "..") {
			return false;
		}
	}
	return true;
}

} // namespace

bool loadJsonManifest(const std::filesystem::path& mainFile, std::vector<JsonDocument>& documents, std::string& error)
{
	documents.clear();
	JsonDocument main{"", mainFile, {}, {}};
	if (!readDocument(main, error)) {
		return false;
	}
	std::vector<std::string> files;
	if (main.json.contains("files")) {
		const json& list = main.json.at("files");
		if (!list.is_array()) {
			error = mainFile.string() + ": \"files\" must be an array of paths";
			return false;
		}
		for (const auto& file : list) {
			if (!file.is_string()) {
				error = mainFile.string() + ": \"files\" must be an array of paths";
				return false;
			}
			files.push_back(file.get<std::string>());
		}
	}
	documents.push_back(std::move(main));

	const auto directory = mainFile.parent_path();
	std::set<std::string> seen;
	for (const auto& file : files) {
		const std::filesystem::path relativePath(file);
		if (!isSafeRelative(relativePath)) {
			error = mainFile.string() + ": bad path in \"files\": " + file;
			return false;
		}
		if (!seen.insert(relativePath.lexically_normal().generic_string()).second) {
			error = mainFile.string() + ": file listed twice: " + file;
			return false;
		}
		JsonDocument document{file, directory / relativePath, {}, {}};
		if (!readDocument(document, error)) {
			return false;
		}
		documents.push_back(std::move(document));
	}
	return true;
}

std::vector<const json*> jsonElements(const JsonDocument& document, const char* arrayKey)
{
	std::vector<const json*> out;
	if (document.json.contains(arrayKey)) {
		const json& array = document.json.at(arrayKey);
		if (!array.is_array()) {
			throw std::runtime_error(std::string("\"") + arrayKey + "\" must be an array");
		}
		for (const auto& element : array) {
			out.push_back(&element);
		}
	} else if (!document.file.empty()) {
		out.push_back(&document.json); // sub-file describing a single element
	}
	return out;
}

bool writeJsonFile(const std::filesystem::path& path, const nlohmann::ordered_json& content)
{
	std::error_code errorCode;
	if (path.has_parent_path()) {
		std::filesystem::create_directories(path.parent_path(), errorCode);
	}
	std::ofstream out(path, std::ios::binary);
	if (!out) {
		return false;
	}
	// Objects: one key per line; arrays of objects: one element per line (diff-friendly, still compact).
	out << "{\n";
	size_t i = 0;
	for (const auto& [key, value] : content.items()) {
		out << " " << nlohmann::ordered_json(key).dump() << ": ";
		if (value.is_array() && !value.empty() && value.front().is_object()) {
			out << "[\n";
			for (size_t k = 0; k < value.size(); ++k) {
				out << "  " << value[k].dump() << (k + 1 < value.size() ? ",\n" : "\n");
			}
			out << " ]";
		} else {
			out << value.dump();
		}
		out << (++i < content.size() ? ",\n" : "\n");
	}
	out << "}\n";
	return bool(out);
}

} // namespace g2d
