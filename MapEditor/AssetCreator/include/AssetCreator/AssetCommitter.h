#pragma once
#include "AssetCreator/AssetDraft.h"
#include "AssetCreator/AssetKinds.h"
#include "Assets/Assets.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace g2d {

enum class DraftState
{
	Ok,
	Warning, // can be committed, but look at the messages (shared id, nothing new to add, ...)
	Error,   // blocks the commit
};

// Validation result of one staging list entry.
struct DraftStatus
{
	DraftState state = DraftState::Ok;
	std::string action; // what a commit does with the entry
	std::vector<std::string> messages;
};

enum class ChangeKind
{
	Created,
	Extended,
	Skipped, // the definition already holds everything the drafts describe
};

struct AssetChange
{
	ChangeKind change = ChangeKind::Created;
	std::string kind; // section key
	int id = 0;
	std::string name;
	std::string file; // relative to Data/
	std::vector<size_t> draftIndices;
};

// What committing the staging list would do; nothing is written while planning.
struct CommitPlan
{
	std::vector<DraftStatus> statuses; // one per draft, in list order
	std::vector<AssetChange> changes;
	std::vector<std::string> errors; // every problem that blocks the commit, naming the entry and the file
	std::vector<std::string> newSheets; // "name: path" of images registered as new sheets
	std::map<std::string, nlohmann::ordered_json> changedFiles; // new content, by file relative to Data/
	std::optional<nlohmann::ordered_json> manifest;             // new Data/assets.json when files are added

	bool ok() const { return errors.empty(); }
	bool writesAnything() const { return !changedFiles.empty() || manifest.has_value(); }
};

struct CommitReport
{
	bool success = false;
	std::vector<AssetChange> created, extended, skipped;
	std::vector<std::string> errors;
	std::vector<std::string> writtenFiles; // relative to the project root
	std::vector<std::string> newSheets;
	std::filesystem::path backupDirectory; // empty when nothing was written
};

// The asset files as they are on disk: the parsed definitions and the raw JSON of every listed file.
struct AssetFiles
{
	std::filesystem::path root;
	std::unique_ptr<Assets> assets = std::make_unique<Assets>();
	std::vector<std::string> files;                         // as listed in the manifest
	std::map<std::string, nlohmann::ordered_json> contents; // key order kept

	std::filesystem::path dataDirectory() const { return root / "Data"; }
	std::filesystem::path manifestFile() const { return dataDirectory() / "assets.json"; }
	// `setup` prepares the loader first (registers the sections of custom asset types).
	bool load(const std::filesystem::path& projectRoot, std::string& error,
	          const std::function<void(Assets&)>& setup = {});
};

struct PlanOptions
{
	// Ids the editor uses for definitions that are not saved yet, by section key: a new asset may not take them.
	std::map<std::string, std::set<int>> reservedIds;
};

// Turns the staging list into asset definitions (stage 4 of the Asset Creator).
//
// Every entry is checked first: the image, the frames against the image size, the id range, the properties and
// the target file. Entries with the same kind and id are merged into one asset. An id that is not defined yet
// becomes a new entry in the target file. An id that is defined already (in any file) is extended in the file
// that defines it, when the definitions match (name, sheet, frame size, properties); otherwise it is a conflict.
// An existing definition is never replaced.
//
// A commit writes nothing unless the whole list is valid and the result loads. It backs up every file it
// changes into Data/.backups/assets-<time>/ first, writes each file to a temporary name and renames it over the
// original, loads the result and rolls everything back on any failure. restoreBackup() undoes a commit.
class AssetCommitter
{
public:
	using FileWriter = std::function<bool(const std::filesystem::path& path, const nlohmann::ordered_json& content)>;

	AssetCommitter(const AssetKindRegistry& kinds, std::filesystem::path root);

	CommitPlan plan(const std::vector<AssetDraft>& drafts, const PlanOptions& options = {}) const;
	CommitReport commit(const std::vector<AssetDraft>& drafts, const PlanOptions& options = {}) const;

	// Puts back the files a commit changed and removes the files it created.
	static bool restoreBackup(const std::filesystem::path& root, const std::filesystem::path& backupDirectory,
	                          std::string& error);

	// Replaces the function writing asset files (tests simulate write failures with it).
	void setFileWriter(FileWriter writer) { m_writeFile = std::move(writer); }
	// Prepares every loader the committer uses to read and check asset files: a custom asset type registers
	// its section here, so its entries load (Assets::registerSection).
	void setAssetsSetup(std::function<void(Assets&)> setup) { m_setupAssets = std::move(setup); }

private:
	bool writeFiles(const CommitPlan& plan, CommitReport& report) const;

	const AssetKindRegistry& m_kinds;
	std::filesystem::path m_root;
	FileWriter m_writeFile;
	std::function<void(Assets&)> m_setupAssets;
};

} // namespace g2d
