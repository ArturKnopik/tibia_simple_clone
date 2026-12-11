// Asset Creator panels: configuration of the asset (stage 2), the staging list (stage 3) and the commit report.
#include "AssetCreatorWindow.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <format>
#include <imgui.h>

namespace g2d {

namespace {

constexpr float ROW_THUMBNAIL = 28.f;
constexpr float DETAILS_WIDTH = 380.f;
constexpr float FRAME_PREVIEW_SIZE = 96.f;
const ImVec4 ERROR_COLOR(1.f, 0.42f, 0.38f, 1.f);
const ImVec4 WARNING_COLOR(1.f, 0.82f, 0.3f, 1.f);
const ImVec4 SUCCESS_COLOR(0.45f, 0.85f, 0.45f, 1.f);

template <size_t N>
bool inputString(const char* label, std::string& value, ImGuiInputTextFlags flags = 0)
{
	char buffer[N];
	std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
	if (!ImGui::InputText(label, buffer, sizeof(buffer), flags)) {
		return false;
	}
	value = buffer;
	return true;
}

// "short sword" -> "short sword 2", "rat 2" -> "rat 3".
std::string nextName(const std::string& name)
{
	size_t digits = name.size();
	while (digits > 0 && std::isdigit(static_cast<unsigned char>(name[digits - 1]))) {
		--digits;
	}
	if (digits == name.size() || name.size() - digits > 6) {
		return name.empty() ? name : name + " 2";
	}
	return name.substr(0, digits) + std::to_string(std::stoi(name.substr(digits)) + 1);
}

// "isSynchronised" -> "Is synchronised".
std::string propertyLabel(const std::string& key)
{
	std::string label;
	for (char character : key) {
		if (std::isupper(static_cast<unsigned char>(character))) {
			label += ' ';
			label += char(std::tolower(static_cast<unsigned char>(character)));
		} else {
			label += character;
		}
	}
	if (!label.empty()) {
		label[0] = char(std::toupper(static_cast<unsigned char>(label[0])));
	}
	return label;
}

const ImVec4& stateColor(DraftState state)
{
	return state == DraftState::Error ? ERROR_COLOR : state == DraftState::Warning ? WARNING_COLOR : SUCCESS_COLOR;
}

const char* stateName(DraftState state)
{
	return state == DraftState::Error ? "Error" : state == DraftState::Warning ? "Warning" : "OK";
}

void messageLines(const std::vector<std::string>& messages)
{
	for (const std::string& message : messages) {
		const bool isError = message.starts_with("Error");
		ImGui::PushStyleColor(ImGuiCol_Text, isError ? ERROR_COLOR : WARNING_COLOR);
		ImGui::TextWrapped("%s", message.c_str());
		ImGui::PopStyleColor();
	}
}

} // namespace

// ------------------------------------------------------------------ configuration

void AssetCreatorWindow::drawConfigPanel()
{
	ImGui::SeparatorText(m_editingIndex ? std::format("Edit list entry {}", *m_editingIndex + 1).c_str() : "Asset");
	if (!m_diskError.empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, ERROR_COLOR);
		ImGui::TextWrapped("The asset files cannot be read: %s", m_diskError.c_str());
		ImGui::PopStyleColor();
	}
	ImGui::PushItemWidth(-110);
	drawKindCombo();
	drawIdField();
	inputString<128>("Name", m_draft.name);
	drawTargetFile();
	ImGui::SeparatorText("Selection");
	drawSelectionFields();
	drawFrameFields();
	if (const AssetKind* kind = currentKind(); kind && !kind->defaultProperties().empty()) {
		ImGui::SeparatorText("Properties");
		drawProperties();
	}
	ImGui::PopItemWidth();
	ImGui::SeparatorText("Preview");
	drawFramePreview(FRAME_PREVIEW_SIZE);
	ImGui::Spacing();
	drawDraftButtons();
}

void AssetCreatorWindow::drawKindCombo()
{
	const AssetKind* current = currentKind();
	if (ImGui::BeginCombo("Type", current ? current->label().c_str() : m_draft.kind.c_str())) {
		for (const auto& kind : m_kinds.kinds()) {
			if (ImGui::Selectable(kind->label().c_str(), kind.get() == current) && kind.get() != current) {
				setKind(kind->key());
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("%s", kind->description().c_str());
			}
		}
		ImGui::EndCombo();
	}
	if (current) {
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("%s", current->description().c_str());
		ImGui::PopTextWrapPos();
	}
}

void AssetCreatorWindow::drawIdField()
{
	const AssetKind* kind = currentKind();
	ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - 80);
	ImGui::InputInt("##id", &m_draft.id);
	ImGui::SameLine();
	if (ImGui::Button("Next free") && kind) {
		m_draft.id = suggestedId(kind->key()).value_or(m_draft.id);
	}
	ImGui::SameLine();
	ImGui::TextUnformatted("ID");
	if (!kind) {
		return;
	}
	if (m_draft.id < kind->minId() || m_draft.id > kind->maxId()) {
		ImGui::TextColored(ERROR_COLOR, "The id must be %d..%d", kind->minId(), kind->maxId());
		return;
	}
	ImGui::PushTextWrapPos();
	if (const auto existing = kind->findExisting(*m_diskFiles.assets, m_draft.id)) {
		ImGui::TextColored(WARNING_COLOR, "Exists: '%s' in Data/%s. A commit adds the new frames to it when the "
		                   "definitions match.",
		                   existing->name.c_str(), existing->file.c_str());
	} else {
		std::optional<size_t> sharedWith;
		for (size_t index = 0; index < m_staging.size() && !sharedWith; ++index) {
			if (m_staging[index].kind == m_draft.kind && m_staging[index].id == m_draft.id &&
			    (!m_editingIndex || *m_editingIndex != index)) {
				sharedWith = index;
			}
		}
		if (sharedWith) {
			ImGui::TextColored(WARNING_COLOR, "Also used by list entry %zu: the frames are merged into one asset.",
			                   *sharedWith + 1);
		} else {
			ImGui::TextColored(SUCCESS_COLOR, "New id");
		}
	}
	ImGui::PopTextWrapPos();
}

void AssetCreatorWindow::drawTargetFile()
{
	const AssetKind* kind = currentKind();
	if (!kind) {
		return;
	}
	if (const auto existing = kind->findExisting(*m_diskFiles.assets, m_draft.id)) {
		ImGui::TextDisabled("Saved in Data/%s (where it is defined)", existing->file.c_str());
		return;
	}
	const std::string shown = m_draft.targetFile.empty() ? kind->defaultFile() : m_draft.targetFile;
	if (ImGui::BeginCombo("Target file", shown.c_str())) {
		std::vector<std::string> files = m_diskFiles.files;
		if (std::find(files.begin(), files.end(), kind->defaultFile()) == files.end()) {
			files.insert(files.begin(), kind->defaultFile());
		}
		for (const std::string& file : files) {
			const bool holdsKind = m_diskFiles.contents.contains(file) && m_diskFiles.contents.at(file).contains(kind->key());
			const std::string label = file + (file == kind->defaultFile() ? "  (default)" : holdsKind ? "" : "  (new section)");
			if (ImGui::Selectable(label.c_str(), file == shown)) {
				m_draft.targetFile = file == kind->defaultFile() ? "" : file;
			}
		}
		ImGui::EndCombo();
	}
	inputString<160>("New file", m_draft.targetFile);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("Path relative to Data/, e.g. items/monsters.json; a new file is added to Data/assets.json");
	}
}

void AssetCreatorWindow::drawSelectionFields()
{
	const SourceImage* image = findImage(m_draft.imagePath);
	ImGui::TextDisabled("Image: %s", m_draft.imagePath.empty() ? "(none)" : m_draft.imagePath.c_str());
	PixelRect& selection = m_draft.selection;
	ImGui::InputInt("X", &selection.x);
	ImGui::InputInt("Y", &selection.y);
	if (ImGui::InputInt("Width", &selection.width)) {
		selection.width = std::max(1, selection.width);
	}
	if (ImGui::InputInt("Height", &selection.height)) {
		selection.height = std::max(1, selection.height);
	}
	// nudge by one pixel
	const float buttonSize = ImGui::GetFrameHeight();
	const float indent = buttonSize + ImGui::GetStyle().ItemSpacing.x;
	ImGui::BeginGroup();
	ImGui::Dummy(ImVec2(indent - ImGui::GetStyle().ItemSpacing.x, 0));
	ImGui::SameLine();
	if (ImGui::ArrowButton("##up", ImGuiDir_Up)) {
		nudgeSelection(0, -1);
	}
	if (ImGui::ArrowButton("##left", ImGuiDir_Left)) {
		nudgeSelection(-1, 0);
	}
	ImGui::SameLine();
	if (ImGui::ArrowButton("##down", ImGuiDir_Down)) {
		nudgeSelection(0, 1);
	}
	ImGui::SameLine();
	if (ImGui::ArrowButton("##right", ImGuiDir_Right)) {
		nudgeSelection(1, 0);
	}
	ImGui::EndGroup();
	ImGui::SameLine();
	ImGui::BeginGroup();
	if (ImGui::Button("Cell size")) {
		selection.width = selection.height = m_gridSize;
	}
	ImGui::SameLine();
	if (ImGui::Button("Whole image") && image) {
		selection = {0, 0, int(image->info.width), int(image->info.height)};
	}
	ImGui::BeginDisabled(!image);
	if (ImGui::Button("Fit into image") && image) {
		selection = clampToImage(selection, int(image->info.width), int(image->info.height));
	}
	ImGui::EndDisabled();
	ImGui::EndGroup();
	if (image && !rectInsideImage(m_draft.frameBounds(), int(image->info.width), int(image->info.height))) {
		ImGui::TextColored(ERROR_COLOR, "The frames reach outside the image (%ux%u)", image->info.width,
		                   image->info.height);
	}
	const int largest = MAX_SPRITE_TILES * m_diskFiles.assets->settings.tileSize;
	if (selection.width > largest || selection.height > largest) {
		ImGui::TextColored(ERROR_COLOR, "Sprites can be at most %dx%d pixels", largest, largest);
	}
}

void AssetCreatorWindow::drawFrameFields()
{
	if (ImGui::InputInt("Frames", &m_draft.frameCount)) {
		m_draft.frameCount = std::clamp(m_draft.frameCount, 1, MAX_SPRITE_FRAMES);
	}
	if (ImGui::InputInt("Per row", &m_draft.frameColumns)) {
		m_draft.frameColumns = std::clamp(m_draft.frameColumns, 0, MAX_SPRITE_FRAMES);
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("Frames per row before the next row starts; 0 = all frames in one row");
	}
	if (m_draft.frameCount > 1) {
		if (ImGui::InputInt("Frame ms", &m_draft.frameMilliseconds, 10)) {
			m_draft.frameMilliseconds = std::max(MIN_FRAME_MILLISECONDS, m_draft.frameMilliseconds);
		}
		ImGui::Checkbox("Synchronised", &m_draft.isSynchronised);
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("Every copy shows the same frame; off: each copy starts at a random frame");
		}
	}
}

// Draws every property of the kind from its default value: checkbox, number, choice or text.
void AssetCreatorWindow::drawProperties()
{
	const AssetKind* kind = currentKind();
	const nlohmann::ordered_json defaults = kind->defaultProperties();
	for (const auto& [key, fallback] : defaults.items()) {
		nlohmann::ordered_json& value = m_draft.properties[key];
		if (value.is_null() || value.type() != fallback.type()) {
			value = fallback;
		}
		const std::string label = propertyLabel(key);
		if (fallback.is_boolean()) {
			bool checked = value.get<bool>();
			if (ImGui::Checkbox(label.c_str(), &checked)) {
				value = checked;
			}
		} else if (fallback.is_number_integer()) {
			int number = value.get<int>();
			if (ImGui::InputInt(label.c_str(), &number)) {
				value = number;
			}
		} else if (fallback.is_string()) {
			const std::vector<std::string> options = kind->propertyOptions(key);
			std::string text = value.get<std::string>();
			if (options.empty()) {
				if (inputString<256>(label.c_str(), text)) {
					value = text;
				}
			} else if (ImGui::BeginCombo(label.c_str(), text.c_str())) {
				for (const std::string& option : options) {
					if (ImGui::Selectable(option.c_str(), option == text)) {
						value = option;
					}
				}
				ImGui::EndCombo();
			}
		}
	}
	if (kind->channelProperty() == "direction" && m_draft.properties.value("direction", "") == "all") {
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("All: the frames hold north, east, south and west in turn (frames / 4 each).");
		ImGui::PopTextWrapPos();
	}
}

void AssetCreatorWindow::drawDraftButtons()
{
	if (m_editingIndex) {
		if (ImGui::Button(std::format("Update entry {}", *m_editingIndex + 1).c_str(), ImVec2(-1, 0))) {
			m_staging[*m_editingIndex] = m_draft;
			m_selectedEntry = m_editingIndex;
			m_editingIndex.reset();
			replan();
		}
		if (ImGui::Button("Cancel edit", ImVec2(-1, 0))) {
			m_editingIndex.reset();
		}
		return;
	}
	ImGui::BeginDisabled(m_draft.imagePath.empty());
	if (ImGui::Button("Add to List", ImVec2(-1, 0))) {
		addDraftToList();
	}
	ImGui::EndDisabled();
	ImGui::Checkbox("Then: next id, next name, move right", &m_advanceAfterAdd);
	ImGui::TextDisabled("The list is saved only by Commit Assets.");
}

void AssetCreatorWindow::setKind(const std::string& kindKey)
{
	const AssetKind* kind = m_kinds.find(kindKey);
	if (!kind) {
		return;
	}
	m_draft.kind = kindKey;
	m_draft.properties = kind->defaultProperties();
	m_draft.targetFile.clear();
	m_draft.id = suggestedId(kindKey).value_or(kind->minId());
	m_advanceAfterAdd = kind->channelProperty().empty(); // the directions of an outfit share one id
}

std::optional<int> AssetCreatorWindow::suggestedId(const std::string& kindKey) const
{
	const AssetKind* kind = m_kinds.find(kindKey);
	if (!kind) {
		return std::nullopt;
	}
	std::set<int> taken;
	for (const AssetDraft& draft : m_staging) {
		if (draft.kind == kindKey) {
			taken.insert(draft.id);
		}
	}
	const PlanOptions options = planOptions();
	if (const auto reserved = options.reservedIds.find(kindKey); reserved != options.reservedIds.end()) {
		taken.insert(reserved->second.begin(), reserved->second.end());
	}
	return kind->nextFreeId(*m_diskFiles.assets, taken);
}

void AssetCreatorWindow::addDraftToList()
{
	m_staging.push_back(m_draft);
	m_selectedEntry = m_staging.size() - 1;
	replan();
	if (!m_advanceAfterAdd) {
		return;
	}
	m_draft.id = suggestedId(m_draft.kind).value_or(m_draft.id);
	m_draft.name = nextName(m_draft.name);
	// the next sprite starts right after the frames just added, wrapping to the next row
	const PixelRect bounds = m_draft.frameBounds();
	m_draft.selection.x = bounds.right();
	if (const SourceImage* image = findImage(m_draft.imagePath);
	    image && m_draft.selection.right() > int(image->info.width)) {
		m_draft.selection.x = 0;
		m_draft.selection.y = bounds.bottom();
	}
}

void AssetCreatorWindow::startEditing(size_t index)
{
	m_editingIndex = index;
	m_selectedEntry = index;
	m_draft = m_staging[index];
	selectImage(m_draft.imagePath);
}

// ------------------------------------------------------------------ staging list

void AssetCreatorWindow::drawStagingList()
{
	size_t errors = 0, warnings = 0;
	for (const DraftStatus& status : m_plan.statuses) {
		errors += status.state == DraftState::Error;
		warnings += status.state == DraftState::Warning;
	}
	ImGui::Text("Staging list: %zu entries", m_staging.size());
	ImGui::SameLine();
	ImGui::TextColored(errors ? ERROR_COLOR : SUCCESS_COLOR, "%zu errors", errors);
	ImGui::SameLine();
	ImGui::TextColored(warnings ? WARNING_COLOR : SUCCESS_COLOR, "%zu warnings", warnings);
	ImGui::SameLine();
	drawCommitBar();

	const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
	                              ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingFixedFit;
	const float tableWidth = std::max(200.f, ImGui::GetContentRegionAvail().x - DETAILS_WIDTH);
	if (ImGui::BeginTable("staging", 9, flags, ImVec2(tableWidth, 0))) {
		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, ROW_THUMBNAIL + 4);
		ImGui::TableSetupColumn("ID");
		ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Type");
		ImGui::TableSetupColumn("Size");
		ImGui::TableSetupColumn("Source");
		ImGui::TableSetupColumn("Commit", ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("Status");
		ImGui::TableSetupColumn("");
		ImGui::TableHeadersRow();
		for (size_t index = 0; index < m_staging.size(); ++index) {
			drawStagingRow(index);
		}
		ImGui::EndTable();
	}
	ImGui::SameLine();
	ImGui::BeginChild("details", ImVec2(0, 0), ImGuiChildFlags_Borders);
	drawEntryDetails();
	ImGui::EndChild();
}

void AssetCreatorWindow::drawStagingRow(size_t index)
{
	const AssetDraft& draft = m_staging[index];
	const DraftStatus status = index < m_plan.statuses.size() ? m_plan.statuses[index] : DraftStatus{};
	const AssetKind* kind = m_kinds.find(draft.kind);
	ImGui::PushID(int(index));
	ImGui::TableNextRow(0, ROW_THUMBNAIL + 2);

	ImGui::TableNextColumn();
	if (const SourceImage* image = findImage(draft.imagePath)) {
		const sf::Vector2f textureSize(image->texture->getSize());
		const PixelRect& rect = draft.selection;
		const float scale = std::min(ROW_THUMBNAIL / float(std::max(1, rect.width)),
		                             ROW_THUMBNAIL / float(std::max(1, rect.height)));
		ImGui::Image(ImTextureID(image->texture->getNativeHandle()),
		             ImVec2(float(rect.width) * scale, float(rect.height) * scale),
		             ImVec2(float(rect.x) / textureSize.x, float(rect.y) / textureSize.y),
		             ImVec2(float(rect.right()) / textureSize.x, float(rect.bottom()) / textureSize.y));
	} else {
		ImGui::Dummy(ImVec2(ROW_THUMBNAIL, ROW_THUMBNAIL));
	}

	ImGui::TableNextColumn();
	const bool selected = m_selectedEntry && *m_selectedEntry == index;
	if (ImGui::Selectable(std::to_string(draft.id).c_str(), selected,
	                      ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap,
	                      ImVec2(0, ROW_THUMBNAIL))) {
		m_selectedEntry = index;
	}
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
		startEditing(index);
	}
	if (ImGui::IsItemHovered() && !status.messages.empty()) {
		ImGui::BeginTooltip();
		ImGui::PushTextWrapPos(420);
		messageLines(status.messages);
		ImGui::PopTextWrapPos();
		ImGui::EndTooltip();
	}
	ImGui::TableNextColumn();
	ImGui::TextUnformatted(draft.name.c_str());
	ImGui::TableNextColumn();
	std::string type = kind ? kind->label() : draft.kind;
	if (kind && !kind->channelProperty().empty()) {
		type += " (" + draft.properties.value(kind->channelProperty(), std::string()) + ")";
	}
	ImGui::TextUnformatted(type.c_str());
	ImGui::TableNextColumn();
	ImGui::Text("%dx%d x%d", draft.selection.width, draft.selection.height, draft.frameCount);
	ImGui::TableNextColumn();
	ImGui::Text("%s @%d,%d", std::filesystem::path(draft.imagePath).filename().string().c_str(), draft.selection.x,
	            draft.selection.y);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("%s", draft.imagePath.c_str());
	}
	ImGui::TableNextColumn();
	ImGui::TextDisabled("%s", status.action.empty() ? "-" : status.action.c_str());
	ImGui::TableNextColumn();
	ImGui::TextColored(stateColor(status.state), "%s", stateName(status.state));
	ImGui::TableNextColumn();
	if (ImGui::SmallButton("Edit")) {
		startEditing(index);
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("Remove")) {
		m_staging.erase(m_staging.begin() + std::ptrdiff_t(index));
		if (m_editingIndex) {
			m_editingIndex = *m_editingIndex == index ? std::nullopt
			                 : *m_editingIndex > index ? std::optional(*m_editingIndex - 1)
			                                           : m_editingIndex;
		}
		m_selectedEntry.reset();
		replan();
	}
	ImGui::PopID();
}

void AssetCreatorWindow::drawEntryDetails()
{
	if (!m_selectedEntry || *m_selectedEntry >= m_staging.size()) {
		ImGui::TextDisabled("Select an entry to see its details.");
		if (!m_plan.errors.empty() && m_staging.empty()) {
			messageLines(m_plan.errors);
		}
		return;
	}
	const size_t index = *m_selectedEntry;
	const AssetDraft& draft = m_staging[index];
	const AssetKind* kind = m_kinds.find(draft.kind);
	const DraftStatus status = index < m_plan.statuses.size() ? m_plan.statuses[index] : DraftStatus{};
	ImGui::Text("Entry %zu: %s %d '%s'", index + 1, kind ? kind->label().c_str() : draft.kind.c_str(), draft.id,
	            draft.name.c_str());
	ImGui::TextColored(stateColor(status.state), "%s", stateName(status.state));
	if (!status.action.empty()) {
		ImGui::SameLine();
		ImGui::TextWrapped("- %s", status.action.c_str());
	}
	ImGui::Separator();
	ImGui::TextWrapped("Image: %s", draft.imagePath.c_str());
	ImGui::Text("First frame: %d,%d  %dx%d", draft.selection.x, draft.selection.y, draft.selection.width,
	            draft.selection.height);
	ImGui::Text("Frames: %d (per row: %d)  %d ms%s", draft.frameCount, draft.frameColumns, draft.frameMilliseconds,
	            draft.isSynchronised ? "" : ", not synchronised");
	if (kind && !kind->findExisting(*m_diskFiles.assets, draft.id)) {
		ImGui::TextWrapped("Target: Data/%s", draft.targetFile.empty() ? kind->defaultFile().c_str()
		                                                               : draft.targetFile.c_str());
	}
	if (!draft.properties.empty()) {
		ImGui::TextWrapped("Properties: %s", draft.properties.dump().c_str());
	}
	ImGui::Separator();
	messageLines(status.messages);
}

void AssetCreatorWindow::drawCommitBar()
{
	if (ImGui::SmallButton("Validate")) {
		refreshDiskAssets();
		replan();
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(m_staging.empty() || !m_plan.ok());
	if (ImGui::SmallButton("Commit Assets")) {
		commitList();
	}
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
		ImGui::SetTooltip(m_plan.ok() ? "Validates the whole list again and writes it to the asset files"
		                              : "Fix every error in the list first; nothing is written while one is left");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(m_staging.empty());
	if (ImGui::SmallButton("Clear list")) {
		ImGui::OpenPopup("Clear the staging list?");
	}
	ImGui::EndDisabled();
	if (ImGui::BeginPopup("Clear the staging list?")) {
		ImGui::Text("Remove all %zu entries from the list?", m_staging.size());
		if (ImGui::Button("Remove all")) {
			m_staging.clear();
			m_editingIndex.reset();
			m_selectedEntry.reset();
			replan();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("Keep")) {
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void AssetCreatorWindow::commitList()
{
	refreshDiskAssets();
	m_report = m_committer.commit(m_staging, planOptions());
	m_openReport = true;
	m_reportRestored = false;
	m_restoreMessage.clear();
	if (m_report->success) {
		m_staging.clear();
		m_editingIndex.reset();
		m_selectedEntry.reset();
		refreshDiskAssets();
		if (onCommitted) {
			onCommitted(*m_report);
		}
	}
	replan();
}

// ------------------------------------------------------------------ report

void AssetCreatorWindow::drawReportPopup()
{
	if (m_openReport) {
		ImGui::OpenPopup("Commit report");
		m_openReport = false;
	}
	ImGui::SetNextWindowSize(ImVec2(640, 0), ImGuiCond_Appearing);
	if (!m_report || !ImGui::BeginPopupModal("Commit report", nullptr)) {
		return;
	}
	const CommitReport& report = *m_report;
	if (report.success) {
		ImGui::TextColored(SUCCESS_COLOR, "The assets were committed.");
	} else {
		ImGui::TextColored(ERROR_COLOR, "Nothing was committed: the asset files are unchanged.");
	}
	const auto changeList = [&](const char* title, const std::vector<AssetChange>& changes) {
		ImGui::SeparatorText(std::format("{} ({})", title, changes.size()).c_str());
		for (const AssetChange& change : changes) {
			const AssetKind* kind = m_kinds.find(change.kind);
			ImGui::BulletText("%s %d '%s' - Data/%s", kind ? kind->label().c_str() : change.kind.c_str(), change.id,
			                  change.name.c_str(), change.file.c_str());
		}
	};
	changeList("Created", report.created);
	changeList("Extended", report.extended);
	changeList("Skipped", report.skipped);
	ImGui::SeparatorText(std::format("Errors ({})", report.errors.size()).c_str());
	ImGui::PushStyleColor(ImGuiCol_Text, ERROR_COLOR);
	ImGui::PushTextWrapPos();
	for (const std::string& error : report.errors) {
		ImGui::BulletText("%s", error.c_str());
	}
	ImGui::PopTextWrapPos();
	ImGui::PopStyleColor();
	if (!report.newSheets.empty() || !report.writtenFiles.empty()) {
		ImGui::SeparatorText("Files");
		for (const std::string& sheet : report.newSheets) {
			ImGui::BulletText("new sheet %s", sheet.c_str());
		}
		for (const std::string& file : report.writtenFiles) {
			ImGui::BulletText("written %s", file.c_str());
		}
	}
	if (report.success && !report.backupDirectory.empty()) {
		ImGui::PushTextWrapPos();
		ImGui::TextDisabled("Backup of the previous files: %s", report.backupDirectory.string().c_str());
		ImGui::PopTextWrapPos();
		ImGui::BeginDisabled(m_reportRestored);
		if (ImGui::Button("Restore the previous state")) {
			std::string error;
			if (AssetCommitter::restoreBackup(m_root, report.backupDirectory, error)) {
				m_reportRestored = true;
				m_restoreMessage = "The asset files are back as they were before this commit.";
				refreshDiskAssets();
				replan();
				if (onRestored) {
					onRestored(report);
				}
			} else {
				m_restoreMessage = "Restoring failed: " + error;
			}
		}
		ImGui::EndDisabled();
	}
	if (!m_restoreMessage.empty()) {
		ImGui::TextWrapped("%s", m_restoreMessage.c_str());
	}
	if (report.success && !m_reportRestored) {
		ImGui::TextDisabled("Restart the server and the client to use the new assets.");
	}
	if (ImGui::Button("Close")) {
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

} // namespace g2d
