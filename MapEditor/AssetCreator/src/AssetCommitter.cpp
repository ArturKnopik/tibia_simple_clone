// Validation and saving of the Asset Creator's staging list.
#include "AssetCreator/AssetCommitter.h"

#include "AssetCreator/ImageImport.h"
#include "Serialization/JsonManifest.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <format>
#include <fstream>
#include <sstream>

namespace g2d {

using ordered_json = nlohmann::ordered_json;

namespace {

constexpr const char* MANIFEST_NAME = "assets.json";
constexpr const char* BACKUP_FOLDER = ".backups";
constexpr const char* BACKUP_RECORD = "backup.json";
constexpr const char* NEW_SHEETS_FILE = "assets/sheets.json";
constexpr int MAX_FRAME_MILLISECONDS = 600000;

std::string readText(const std::filesystem::path& path)
{
	std::ifstream in(path, std::ios::binary);
	std::stringstream text;
	text << in.rdbuf();
	return text.str();
}

std::string lowerCase(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(),
	               [](unsigned char character) { return char(std::tolower(character)); });
	return text;
}

bool isSafeRelativePath(const std::filesystem::path& path)
{
	if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
		return false;
	}
	return std::none_of(path.begin(), path.end(), [](const std::filesystem::path& part) { return part == ".."; });
}

// Sheet name from an image file name: letters, digits, '_' and '-'.
std::string sheetNameFromPath(const std::string& imagePath)
{
	std::string name = lowerCase(std::filesystem::path(imagePath).stem().string());
	for (char& character : name) {
		if (!std::isalnum(static_cast<unsigned char>(character)) && character != '_' && character != '-') {
			character = '_';
		}
	}
	return name.empty() ? "sheet" : name;
}

std::string propertiesWithout(const ordered_json& properties, const std::string& channelProperty)
{
	ordered_json copy = properties;
	if (!channelProperty.empty()) {
		copy.erase(channelProperty);
	}
	return copy.dump();
}

std::string timestamp()
{
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	return std::format("{:%Y%m%d-%H%M%S}", now);
}

bool copyFileReplacing(const std::filesystem::path& source, const std::filesystem::path& destination,
                       std::string& error)
{
	std::error_code errorCode;
	if (destination.has_parent_path()) {
		std::filesystem::create_directories(destination.parent_path(), errorCode);
	}
	std::filesystem::path temporary = destination;
	temporary += ".restoring";
	if (!std::filesystem::copy_file(source, temporary, std::filesystem::copy_options::overwrite_existing,
	                                errorCode)) {
		error = "cannot copy " + source.string() + " to " + destination.string() + ": " + errorCode.message();
		return false;
	}
	std::filesystem::rename(temporary, destination, errorCode);
	if (errorCode) {
		error = "cannot replace " + destination.string() + ": " + errorCode.message();
		std::filesystem::remove(temporary, errorCode);
		return false;
	}
	return true;
}

// ------------------------------------------------------------------ planning

class Planner
{
public:
	Planner(const AssetKindRegistry& kinds, const std::filesystem::path& root, const AssetFiles& files,
	        const std::vector<AssetDraft>& drafts, const PlanOptions& options,
	        const std::function<void(Assets&)>& setupAssets, CommitPlan& plan) :
	    m_kinds(kinds), m_root(root), m_files(files), m_assets(*files.assets), m_drafts(drafts), m_options(options),
	    m_setupAssets(setupAssets), m_plan(plan), m_working(files.contents)
	{
		m_plan.statuses.resize(drafts.size());
		for (const auto& [name, path] : m_assets.sheets) {
			m_sheetByPath[path] = name;
		}
	}

	void run()
	{
		for (size_t index = 0; index < m_drafts.size(); ++index) {
			validateDraft(index);
		}
		buildGroups();
		for (Group& group : m_groups) {
			planGroup(group);
		}
		addNewSheets();
		if (m_plan.ok() && !m_touched.empty()) {
			verifyResultLoads();
		}
		finish();
	}

private:
	struct Group
	{
		const AssetKind* kind = nullptr;
		AssetGroup asset;
		std::string targetFile;
	};

	struct ImageCheck
	{
		bool valid = false;
		ImageInfo info;
		std::string error;
	};

	std::string label(size_t index) const
	{
		const AssetDraft& draft = m_drafts[index];
		const AssetKind* kind = m_kinds.find(draft.kind);
		return "Entry " + std::to_string(index + 1) + " '" + draft.name + "' (" +
		       (kind ? kind->label() : draft.kind) + " " + std::to_string(draft.id) + ")";
	}
	void error(size_t index, const std::string& message)
	{
		m_plan.statuses[index].state = DraftState::Error;
		m_plan.statuses[index].messages.push_back("Error: " + message);
		m_plan.errors.push_back(label(index) + ": " + message);
	}
	void warning(size_t index, const std::string& message)
	{
		DraftStatus& status = m_plan.statuses[index];
		if (status.state == DraftState::Ok) {
			status.state = DraftState::Warning;
		}
		status.messages.push_back("Warning: " + message);
	}
	bool failed(size_t index) const { return m_plan.statuses[index].state == DraftState::Error; }

	const ImageCheck& image(const std::string& imagePath)
	{
		auto [entry, inserted] = m_images.try_emplace(imagePath);
		if (inserted) {
			ImageCheck& check = entry->second;
			const std::filesystem::path file = m_root / imagePath;
			if (!isSafeRelativePath(imagePath) || !isInsideDirectory(file, m_root / ASSETS_FOLDER)) {
				check.error = "the image must be inside Assets/ (" + imagePath + ")";
			} else {
				check.valid = inspectImage(file, check.info, check.error);
			}
		}
		return entry->second;
	}

	// Sheet the image is registered as, or a new unique sheet name for it.
	std::string sheetFor(const std::string& imagePath)
	{
		if (const auto known = m_sheetByPath.find(imagePath); known != m_sheetByPath.end()) {
			return known->second;
		}
		const std::string base = sheetNameFromPath(imagePath);
		std::string name = base;
		for (int suffix = 2; m_assets.sheets.contains(name) || m_newSheets.contains(name); ++suffix) {
			name = base + "_" + std::to_string(suffix);
		}
		m_newSheets[name] = imagePath;
		m_sheetByPath[imagePath] = name;
		return name;
	}

	std::optional<std::string> targetFileProblem(const std::string& file) const
	{
		const std::filesystem::path path(file);
		if (!isSafeRelativePath(path)) {
			return "the target file must be a path inside Data/ ('" + file + "')";
		}
		if (lowerCase(path.extension().string()) != ".json") {
			return "the target file must be a .json file ('" + file + "')";
		}
		if (file == MANIFEST_NAME) {
			return std::string("the target file cannot be the manifest Data/assets.json");
		}
		if (*path.begin() == BACKUP_FOLDER) {
			return std::string("the target file cannot be in the backup folder");
		}
		const bool listed = std::find(m_files.files.begin(), m_files.files.end(), file) != m_files.files.end();
		std::error_code errorCode;
		if (!listed && std::filesystem::exists(m_files.dataDirectory() / path, errorCode)) {
			return "Data/" + file + " exists but is not listed in Data/assets.json; pick a listed file or a new name";
		}
		return std::nullopt;
	}

	std::string normalisedTarget(const AssetDraft& draft, const AssetKind& kind) const
	{
		const std::string file = draft.targetFile.empty() ? kind.defaultFile() : draft.targetFile;
		return std::filesystem::path(file).lexically_normal().generic_string();
	}

	void validateDraft(size_t index)
	{
		const AssetDraft& draft = m_drafts[index];
		const AssetKind* kind = m_kinds.find(draft.kind);
		if (!kind) {
			error(index, "unknown asset type '" + draft.kind + "'");
			return;
		}
		if (draft.id < kind->minId() || draft.id > kind->maxId()) {
			error(index, "the id must be " + std::to_string(kind->minId()) + ".." + std::to_string(kind->maxId()));
		}
		if (draft.name.empty()) {
			error(index, "the name is empty");
		}
		std::vector<std::string> problems;
		kind->validateProperties(draft.properties, problems);
		for (const std::string& problem : problems) {
			error(index, problem);
		}
		if (const auto problem = targetFileProblem(normalisedTarget(draft, *kind))) {
			error(index, *problem);
		}

		const int largest = MAX_SPRITE_TILES * m_assets.settings.tileSize;
		if (draft.selection.width < 1 || draft.selection.height < 1 || draft.selection.width > largest ||
		    draft.selection.height > largest) {
			error(index, "the frame size must be 1.." + std::to_string(largest) + " pixels (is " +
			                 std::to_string(draft.selection.width) + "x" + std::to_string(draft.selection.height) +
			                 ")");
		}
		if (draft.selection.x < 0 || draft.selection.y < 0) {
			error(index, "the selection starts outside the image (x and y must be 0 or more)");
		}
		if (draft.frameCount < 1 || draft.frameCount > MAX_SPRITE_FRAMES) {
			error(index, "the frame count must be 1.." + std::to_string(MAX_SPRITE_FRAMES));
		}
		if (draft.frameColumns < 0) {
			error(index, "frames per row cannot be negative");
		}
		if (draft.frameCount > 1 &&
		    (draft.frameMilliseconds < MIN_FRAME_MILLISECONDS || draft.frameMilliseconds > MAX_FRAME_MILLISECONDS)) {
			error(index, "the frame time must be " + std::to_string(MIN_FRAME_MILLISECONDS) + ".." +
			                 std::to_string(MAX_FRAME_MILLISECONDS) + " ms");
		}
		const size_t channelCount = kind->channelsOf(draft).size();
		if (draft.frameCount >= 1 && size_t(draft.frameCount) % channelCount != 0) {
			error(index, "the " + std::to_string(draft.frameCount) + " frames cannot be split evenly over " +
			                 std::to_string(channelCount) + " directions");
		}

		if (draft.imagePath.empty()) {
			error(index, "no image");
			return;
		}
		const ImageCheck& check = image(draft.imagePath);
		if (!check.valid) {
			error(index, check.error);
			return;
		}
		if (draft.frameCount >= 1 && draft.frameCount <= MAX_SPRITE_FRAMES && draft.selection.width > 0 &&
		    draft.selection.height > 0) {
			const std::vector<PixelRect> frames = draft.frameRects();
			for (size_t frame = 0; frame < frames.size(); ++frame) {
				const PixelRect& rect = frames[frame];
				if (!rectInsideImage(rect, int(check.info.width), int(check.info.height))) {
					error(index, std::format("frame {} at {},{} ({}x{}) lies outside the image {} ({}x{})", frame + 1,
					                         rect.x, rect.y, rect.width, rect.height, draft.imagePath,
					                         check.info.width, check.info.height));
					break;
				}
			}
		}
	}

	// Merges the valid drafts with the same kind and id; later drafts must match the first one.
	void buildGroups()
	{
		std::map<std::pair<std::string, int>, size_t> groupByKey;
		for (size_t index = 0; index < m_drafts.size(); ++index) {
			if (failed(index)) {
				continue;
			}
			const AssetDraft& draft = m_drafts[index];
			const AssetKind& kind = *m_kinds.find(draft.kind);
			const std::string sheet = sheetFor(draft.imagePath);
			const std::string target = normalisedTarget(draft, kind);
			const auto [found, inserted] = groupByKey.try_emplace({draft.kind, draft.id}, m_groups.size());
			if (inserted) {
				Group group;
				group.kind = &kind;
				group.targetFile = target;
				group.asset.kind = draft.kind;
				group.asset.id = draft.id;
				group.asset.name = draft.name;
				group.asset.sheet = sheet;
				group.asset.width = draft.selection.width;
				group.asset.height = draft.selection.height;
				group.asset.frameMilliseconds = draft.frameMilliseconds;
				group.asset.isSynchronised = draft.isSynchronised;
				group.asset.properties = draft.properties;
				if (!kind.channelProperty().empty()) {
					group.asset.properties.erase(kind.channelProperty());
				}
				m_groups.push_back(std::move(group));
			} else if (!mergeable(index, m_groups[found->second], sheet, target)) {
				continue;
			}
			Group& group = m_groups[found->second];
			group.asset.draftIndices.push_back(index);
			addFrames(index, group);
		}
		for (const Group& group : m_groups) {
			if (group.asset.draftIndices.size() < 2) {
				continue;
			}
			std::string entries;
			for (size_t index : group.asset.draftIndices) {
				entries += (entries.empty() ? "" : ", ") + std::to_string(index + 1);
			}
			for (size_t index : group.asset.draftIndices) {
				warning(index, "entries " + entries + " share this id: their frames make up one asset");
			}
		}
	}

	bool mergeable(size_t index, const Group& group, const std::string& sheet, const std::string& target)
	{
		const AssetDraft& draft = m_drafts[index];
		const size_t first = group.asset.draftIndices.front();
		std::string differences;
		const auto differs = [&](const std::string& what) { differences += (differences.empty() ? "" : ", ") + what; };
		if (draft.name != group.asset.name) {
			differs("name");
		}
		if (sheet != group.asset.sheet) {
			differs("image");
		}
		if (draft.selection.width != group.asset.width || draft.selection.height != group.asset.height) {
			differs("frame size");
		}
		if (propertiesWithout(draft.properties, group.kind->channelProperty()) != group.asset.properties.dump()) {
			differs("properties");
		}
		if (draft.frameMilliseconds != group.asset.frameMilliseconds ||
		    draft.isSynchronised != group.asset.isSynchronised) {
			differs("frame timing");
		}
		if (target != group.targetFile) {
			differs("target file");
		}
		if (differences.empty()) {
			return true;
		}
		error(index, "has the same id as entry " + std::to_string(first + 1) + " but a different " + differences +
		                 "; give it another id or make them equal");
		return false;
	}

	void addFrames(size_t index, Group& group)
	{
		const AssetDraft& draft = m_drafts[index];
		const std::vector<std::string> channels = group.kind->channelsOf(draft);
		const std::vector<PixelRect> rects = draft.frameRects();
		const size_t perChannel = rects.size() / channels.size();
		for (size_t channel = 0; channel < channels.size(); ++channel) {
			std::vector<SpriteFrame>& frames = group.asset.framesByChannel[channels[channel]];
			for (size_t frame = channel * perChannel; frame < (channel + 1) * perChannel; ++frame) {
				const SpriteFrame position{rects[frame].x, rects[frame].y};
				if (std::find(frames.begin(), frames.end(), position) == frames.end()) {
					frames.push_back(position);
				} else {
					warning(index, std::format("the frame at {},{} is listed twice; it is used once", position.x,
					                           position.y));
				}
			}
		}
	}

	void groupError(const Group& group, const std::string& message)
	{
		for (size_t index : group.asset.draftIndices) {
			error(index, message);
		}
	}

	std::string describe(const Group& group) const
	{
		return group.kind->label() + " " + std::to_string(group.asset.id) + " '" + group.asset.name + "'";
	}

	void checkNameUnique(Group& group, std::map<std::pair<std::string, std::string>, int>& namesInList)
	{
		const auto report = [&](const std::string& message) {
			if (group.kind->namesMustBeUnique()) {
				groupError(group, message);
			} else {
				for (size_t index : group.asset.draftIndices) {
					warning(index, message);
				}
			}
		};
		const auto [found, inserted] = namesInList.try_emplace({group.asset.kind, group.asset.name}, group.asset.id);
		if (!inserted && found->second != group.asset.id) {
			report("the name is also used by id " + std::to_string(found->second) + " in the list");
		}
		if (const auto other = group.kind->findIdByName(m_assets, group.asset.name); other && *other != group.asset.id) {
			const auto existing = group.kind->findExisting(m_assets, *other);
			report("the name is already used by id " + std::to_string(*other) +
			       (existing ? " in Data/" + existing->file : std::string()));
		}
	}

	void planGroup(Group& group)
	{
		if (std::any_of(group.asset.draftIndices.begin(), group.asset.draftIndices.end(),
		                [&](size_t index) { return failed(index); })) {
			return;
		}
		checkNameUnique(group, m_namesInList);
		const std::string key = group.kind->key();
		const auto existing = group.kind->findExisting(m_assets, group.asset.id);
		if (existing) {
			planExtension(group, *existing);
			return;
		}
		const auto reserved = m_options.reservedIds.find(key);
		if (reserved != m_options.reservedIds.end() && reserved->second.contains(group.asset.id)) {
			groupError(group, "the id is used in the editor by a definition that is not saved yet; save the assets "
			                  "first or pick another id");
			return;
		}
		planCreation(group);
	}

	ordered_json* findEntry(const std::string& file, const std::string& key, int id)
	{
		const auto content = m_working.find(file);
		if (content == m_working.end() || !content->second.contains(key) || !content->second.at(key).is_array()) {
			return nullptr;
		}
		for (ordered_json& entry : content->second.at(key)) {
			if (entry.is_object() && entry.value("id", -1) == id) {
				return &entry;
			}
		}
		return nullptr;
	}

	void planExtension(Group& group, const ExistingAsset& existing)
	{
		ordered_json* entry = findEntry(existing.file, group.kind->key(), group.asset.id);
		if (!entry) {
			groupError(group, describe(group) + ": the definition was not found in Data/" + existing.file);
			return;
		}
		ordered_json candidate = *entry;
		ExtendResult result = ExtendResult::Unchanged;
		try {
			result = group.kind->extendEntry(candidate, group.asset, m_assets);
		} catch (const AssetConflict& conflict) {
			groupError(group, "cannot extend " + group.kind->label() + " " + std::to_string(group.asset.id) + " '" +
			                      existing.name + "' defined in Data/" + existing.file + ": " + conflict.what());
			return;
		}
		AssetChange change{ChangeKind::Skipped, group.kind->key(), group.asset.id, existing.name, existing.file,
		                   group.asset.draftIndices};
		if (result == ExtendResult::Extended) {
			*entry = std::move(candidate);
			m_touched.insert(existing.file);
			change.change = ChangeKind::Extended;
			useSheet(group.asset.sheet);
			for (size_t index : group.asset.draftIndices) {
				m_plan.statuses[index].action = "extends " + describe(group) + " in Data/" + existing.file;
			}
		} else {
			for (size_t index : group.asset.draftIndices) {
				m_plan.statuses[index].action = "skipped: already in Data/" + existing.file;
				warning(index, "Data/" + existing.file + " already defines " + describe(group) +
				                   " with these frames; nothing to add");
			}
		}
		m_plan.changes.push_back(std::move(change));
	}

	// The section array of a file, created when missing; null when the file holds something else under the key.
	ordered_json* sectionArray(const std::string& file, const std::string& key)
	{
		ordered_json& content = m_working[file];
		if (content.is_null()) {
			content = ordered_json::object();
		}
		if (!content.is_object()) {
			return nullptr;
		}
		if (!content.contains(key)) {
			content[key] = ordered_json::array();
		}
		return content.at(key).is_array() ? &content.at(key) : nullptr;
	}

	void addToManifest(const std::string& file)
	{
		const bool listed = std::find(m_files.files.begin(), m_files.files.end(), file) != m_files.files.end();
		if (!listed && std::find(m_addedFiles.begin(), m_addedFiles.end(), file) == m_addedFiles.end()) {
			m_addedFiles.push_back(file);
		}
	}

	void planCreation(Group& group)
	{
		std::vector<std::string> problems;
		group.kind->validateNewAsset(group.asset, problems);
		for (const std::string& problem : problems) {
			groupError(group, problem);
		}
		if (!problems.empty()) {
			return;
		}
		ordered_json* section = sectionArray(group.targetFile, group.kind->key());
		if (!section) {
			groupError(group, "Data/" + group.targetFile + ": \"" + group.kind->key() + "\" is not a list");
			return;
		}
		section->push_back(group.kind->createEntry(group.asset));
		m_touched.insert(group.targetFile);
		addToManifest(group.targetFile);
		useSheet(group.asset.sheet);
		for (size_t index : group.asset.draftIndices) {
			m_plan.statuses[index].action = "creates " + describe(group) + " in Data/" + group.targetFile;
		}
		m_plan.changes.push_back({ChangeKind::Created, group.kind->key(), group.asset.id, group.asset.name,
		                          group.targetFile, group.asset.draftIndices});
	}

	void useSheet(const std::string& sheet)
	{
		if (m_newSheets.contains(sheet)) {
			m_usedNewSheets.insert(sheet);
		}
	}

	void addNewSheets()
	{
		if (m_usedNewSheets.empty()) {
			return;
		}
		// next to the sheets that exist already
		const std::string file = m_assets.sheetFiles.empty() ? NEW_SHEETS_FILE : m_assets.sheetFiles.begin()->second;
		ordered_json& content = m_working[file];
		if (content.is_null()) {
			content = ordered_json::object();
		}
		if (!content.contains("sheets")) {
			content["sheets"] = ordered_json::object();
		}
		for (const std::string& sheet : m_usedNewSheets) {
			content["sheets"][sheet] = m_newSheets.at(sheet);
			m_plan.newSheets.push_back(sheet + ": " + m_newSheets.at(sheet));
		}
		m_touched.insert(file);
		addToManifest(file);
	}

	ordered_json manifestJson() const
	{
		std::vector<std::string> files = m_files.files;
		files.insert(files.end(), m_addedFiles.begin(), m_addedFiles.end());
		return {{"version", ASSET_FORMAT_VERSION}, {"files", files}};
	}

	// Writes the result to a scratch folder and loads it like the game does.
	void verifyResultLoads()
	{
		const std::filesystem::path scratch =
		    std::filesystem::temp_directory_path() /
		    ("g2d_asset_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		std::string loadError;
		bool written = writeJsonFile(scratch / MANIFEST_NAME, manifestJson());
		for (const auto& [file, content] : m_working) {
			written = written && writeJsonFile(scratch / file, content);
		}
		Assets result;
		if (m_setupAssets) {
			m_setupAssets(result);
		}
		if (!written) {
			m_plan.errors.push_back("cannot write the check copy in " + scratch.string());
		} else if (!result.load(scratch / MANIFEST_NAME, loadError)) {
			m_plan.errors.push_back("the changed asset files would not load: " + loadError);
		}
		std::error_code errorCode;
		std::filesystem::remove_all(scratch, errorCode);
	}

	void finish()
	{
		for (const std::string& file : m_touched) {
			m_plan.changedFiles[file] = m_working.at(file);
		}
		if (!m_addedFiles.empty()) {
			m_plan.manifest = manifestJson();
		}
		if (!m_plan.ok()) {
			m_plan.changedFiles.clear();
			m_plan.manifest.reset();
		}
	}

	const AssetKindRegistry& m_kinds;
	const std::filesystem::path& m_root;
	const AssetFiles& m_files;
	const Assets& m_assets;
	const std::vector<AssetDraft>& m_drafts;
	const PlanOptions& m_options;
	const std::function<void(Assets&)>& m_setupAssets;
	CommitPlan& m_plan;

	std::map<std::string, ordered_json> m_working; // asset files with the planned changes
	std::set<std::string> m_touched;
	std::vector<std::string> m_addedFiles; // files to add to the manifest
	std::vector<Group> m_groups;
	std::map<std::string, ImageCheck> m_images;
	std::map<std::string, std::string> m_sheetByPath;
	std::map<std::string, std::string> m_newSheets; // name -> image path
	std::set<std::string> m_usedNewSheets;
	std::map<std::pair<std::string, std::string>, int> m_namesInList;
};

} // namespace

// ------------------------------------------------------------------ AssetFiles

bool AssetFiles::load(const std::filesystem::path& projectRoot, std::string& error,
                      const std::function<void(Assets&)>& setup)
{
	root = projectRoot;
	files.clear();
	contents.clear();
	assets = std::make_unique<Assets>();
	if (setup) {
		setup(*assets);
	}
	if (!assets->load(manifestFile(), error)) {
		return false;
	}
	std::vector<JsonDocument> documents;
	if (!loadJsonManifest(manifestFile(), documents, error)) {
		return false;
	}
	for (size_t index = 1; index < documents.size(); ++index) {
		ordered_json content = ordered_json::parse(documents[index].text, nullptr, false);
		if (!content.is_object()) {
			error = documents[index].path.string() + ": not a JSON object";
			return false;
		}
		files.push_back(documents[index].file);
		contents[documents[index].file] = std::move(content);
	}
	return true;
}

// ------------------------------------------------------------------ AssetCommitter

AssetCommitter::AssetCommitter(const AssetKindRegistry& kinds, std::filesystem::path root) :
    m_kinds(kinds), m_root(std::move(root)),
    m_writeFile([](const std::filesystem::path& path, const ordered_json& content) {
	    return writeJsonFile(path, content);
    })
{
}

CommitPlan AssetCommitter::plan(const std::vector<AssetDraft>& drafts, const PlanOptions& options) const
{
	CommitPlan plan;
	AssetFiles files;
	std::string error;
	if (!files.load(m_root, error, m_setupAssets)) {
		plan.statuses.resize(drafts.size());
		plan.errors.push_back("the asset files cannot be read: " + error);
		for (DraftStatus& status : plan.statuses) {
			status.state = DraftState::Error;
			status.messages.push_back("Error: the asset files cannot be read: " + error);
		}
		return plan;
	}
	Planner(m_kinds, m_root, files, drafts, options, m_setupAssets, plan).run();
	return plan;
}

CommitReport AssetCommitter::commit(const std::vector<AssetDraft>& drafts, const PlanOptions& options) const
{
	CommitReport report;
	const CommitPlan plan = this->plan(drafts, options);
	if (drafts.empty()) {
		report.errors.push_back("the list is empty");
		return report;
	}
	if (!plan.ok()) {
		report.errors = plan.errors;
		return report;
	}
	for (const AssetChange& change : plan.changes) {
		(change.change == ChangeKind::Created    ? report.created
		 : change.change == ChangeKind::Extended ? report.extended
		                                         : report.skipped)
		    .push_back(change);
	}
	report.newSheets = plan.newSheets;
	if (plan.writesAnything() && !writeFiles(plan, report)) {
		report.created.clear();
		report.extended.clear();
		report.newSheets.clear();
		return report;
	}
	report.success = true;
	return report;
}

bool AssetCommitter::writeFiles(const CommitPlan& plan, CommitReport& report) const
{
	const std::filesystem::path dataDirectory = m_root / "Data";
	std::vector<std::pair<std::string, const ordered_json*>> outputs;
	for (const auto& [file, content] : plan.changedFiles) {
		outputs.emplace_back(file, &content);
	}
	if (plan.manifest) {
		outputs.emplace_back(MANIFEST_NAME, &*plan.manifest);
	}

	// back up what is there now
	std::error_code errorCode;
	std::filesystem::path backup = dataDirectory / BACKUP_FOLDER / ("assets-" + timestamp());
	for (int suffix = 2; std::filesystem::exists(backup, errorCode); ++suffix) {
		backup = dataDirectory / BACKUP_FOLDER / ("assets-" + timestamp() + "-" + std::to_string(suffix));
	}
	ordered_json record = {{"modified", ordered_json::array()}, {"created", ordered_json::array()}};
	for (const auto& [file, content] : outputs) {
		const std::filesystem::path original = dataDirectory / file;
		if (!std::filesystem::exists(original, errorCode)) {
			record["created"].push_back(file);
			continue;
		}
		std::filesystem::create_directories((backup / file).parent_path(), errorCode);
		if (!std::filesystem::copy_file(original, backup / file, errorCode)) {
			report.errors.push_back("cannot back up Data/" + file + ": " + errorCode.message() + "; nothing was written");
			return false;
		}
		record["modified"].push_back(file);
	}
	if (!writeJsonFile(backup / BACKUP_RECORD, record)) {
		report.errors.push_back("cannot write the backup record in " + backup.string() + "; nothing was written");
		return false;
	}
	report.backupDirectory = backup;

	const auto rollBack = [&](const std::string& reason) {
		std::string restoreError;
		if (restoreBackup(m_root, backup, restoreError)) {
			report.errors.push_back(reason + "; every file was restored");
		} else {
			report.errors.push_back(reason + "; restoring failed (" + restoreError + "), the backup is in " +
			                        backup.string());
		}
		report.writtenFiles.clear();
	};
	for (const auto& [file, content] : outputs) {
		const std::filesystem::path destination = dataDirectory / file;
		std::filesystem::path temporary = destination;
		temporary += ".tmp";
		if (!m_writeFile(temporary, *content)) {
			std::filesystem::remove(temporary, errorCode);
			rollBack("cannot write Data/" + file);
			return false;
		}
		std::filesystem::rename(temporary, destination, errorCode);
		if (errorCode) {
			const std::string reason = errorCode.message();
			std::filesystem::remove(temporary, errorCode);
			rollBack("cannot replace Data/" + file + " (" + reason + ")");
			return false;
		}
		report.writtenFiles.push_back("Data/" + file);
	}
	Assets result;
	if (m_setupAssets) {
		m_setupAssets(result);
	}
	std::string loadError;
	if (!result.load(dataDirectory / MANIFEST_NAME, loadError)) {
		rollBack("the written asset files do not load (" + loadError + ")");
		return false;
	}
	return true;
}

bool AssetCommitter::restoreBackup(const std::filesystem::path& root, const std::filesystem::path& backupDirectory,
                                   std::string& error)
{
	const ordered_json record = ordered_json::parse(readText(backupDirectory / BACKUP_RECORD), nullptr, false);
	if (!record.is_object() || !record.value("modified", ordered_json()).is_array() ||
	    !record.value("created", ordered_json()).is_array()) {
		error = "no backup record in " + backupDirectory.string();
		return false;
	}
	const std::filesystem::path dataDirectory = root / "Data";
	bool restored = true;
	for (const ordered_json& file : record.at("modified")) {
		if (!file.is_string() || !isSafeRelativePath(file.get<std::string>())) {
			error = "invalid entry in the backup record";
			return false;
		}
		std::string copyError;
		if (!copyFileReplacing(backupDirectory / file.get<std::string>(), dataDirectory / file.get<std::string>(),
		                       copyError)) {
			error += (error.empty() ? "" : "; ") + copyError;
			restored = false;
		}
	}
	for (const ordered_json& file : record.at("created")) {
		if (!file.is_string() || !isSafeRelativePath(file.get<std::string>())) {
			error = "invalid entry in the backup record";
			return false;
		}
		std::error_code errorCode;
		std::filesystem::remove(dataDirectory / file.get<std::string>(), errorCode);
		if (errorCode) {
			error += (error.empty() ? "" : "; ") + ("cannot remove Data/" + file.get<std::string>());
			restored = false;
		}
	}
	return restored;
}

} // namespace g2d
