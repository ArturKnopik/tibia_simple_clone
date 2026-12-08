#include "Serialization/JsonManifest.h"

#include <fstream>
#include <set>
#include <sstream>

namespace g2d {

using json = nlohmann::json;

namespace {

bool readDocument(JsonDocument& doc, std::string& error) {
    std::ifstream in(doc.path, std::ios::binary);
    if (!in) {
        error = "cannot open " + doc.path.string();
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    doc.text = ss.str();
    doc.json = json::parse(doc.text, nullptr, false);
    if (doc.json.is_discarded() || !doc.json.is_object()) {
        error = "invalid JSON in " + doc.path.string();
        return false;
    }
    return true;
}

// Sub-file paths are relative and must stay inside the main file's directory.
bool isSafeRelative(const std::filesystem::path& p) {
    if (p.empty() || p.is_absolute() || p.has_root_name()) {
        return false;
    }
    for (const auto& part : p) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

}  // namespace

bool loadJsonManifest(const std::filesystem::path& mainFile, std::vector<JsonDocument>& docs, std::string& error) {
    docs.clear();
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
        for (const auto& f : list) {
            if (!f.is_string()) {
                error = mainFile.string() + ": \"files\" must be an array of paths";
                return false;
            }
            files.push_back(f.get<std::string>());
        }
    }
    docs.push_back(std::move(main));

    const auto dir = mainFile.parent_path();
    std::set<std::string> seen;
    for (const auto& file : files) {
        const std::filesystem::path rel(file);
        if (!isSafeRelative(rel)) {
            error = mainFile.string() + ": bad path in \"files\": " + file;
            return false;
        }
        if (!seen.insert(rel.lexically_normal().generic_string()).second) {
            error = mainFile.string() + ": file listed twice: " + file;
            return false;
        }
        JsonDocument doc{file, dir / rel, {}, {}};
        if (!readDocument(doc, error)) {
            return false;
        }
        docs.push_back(std::move(doc));
    }
    return true;
}

std::vector<const json*> jsonElements(const JsonDocument& doc, const char* arrayKey) {
    std::vector<const json*> out;
    if (doc.json.contains(arrayKey)) {
        const json& arr = doc.json.at(arrayKey);
        if (!arr.is_array()) {
            throw std::runtime_error(std::string("\"") + arrayKey + "\" must be an array");
        }
        for (const auto& e : arr) {
            out.push_back(&e);
        }
    } else if (!doc.file.empty()) {
        out.push_back(&doc.json);  // sub-file describing a single element
    }
    return out;
}

bool writeJsonFile(const std::filesystem::path& path, const nlohmann::ordered_json& j) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    // Objects: one key per line; arrays of objects: one element per line (diff-friendly, still compact).
    out << "{\n";
    size_t i = 0;
    for (const auto& [key, value] : j.items()) {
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
        out << (++i < j.size() ? ",\n" : "\n");
    }
    out << "}\n";
    return bool(out);
}

}  // namespace g2d
