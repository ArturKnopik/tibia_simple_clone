// Asset Creator window: layout, image import (stage 1) and the file pickers.
#include "AssetCreatorWindow.h"

#include "NativeFileDialog.h"

#include <algorithm>
#include <cstdio>
#include <imgui.h>

namespace g2d {

namespace {

constexpr float IMPORT_PANEL_WIDTH = 260.f;
constexpr float CONFIG_PANEL_WIDTH = 350.f;
constexpr float STAGING_LIST_HEIGHT = 260.f;
constexpr float MINIMUM_TOP_HEIGHT = 320.f;
const ImVec4 ERROR_COLOR(1.f, 0.42f, 0.38f, 1.f);
const ImVec4 SUCCESS_COLOR(0.45f, 0.85f, 0.45f, 1.f);

void copyToBuffer(char* buffer, size_t size, const std::string& text) { std::snprintf(buffer, size, "%s", text.c_str()); }

} // namespace

AssetCreatorWindow::AssetCreatorWindow(std::filesystem::path root, const AssetKindRegistry& kinds) :
    m_root(std::move(root)), m_kinds(kinds), m_committer(kinds, m_root)
{
}

void AssetCreatorWindow::open()
{
	m_open = true;
	refreshProjectFolders();
	refreshDiskAssets();
	if (m_firstOpen) {
		m_firstOpen = false;
		m_browserDirectory = m_root;
		setKind(m_kinds.kinds().empty() ? "items" : m_kinds.kinds().front()->key());
	}
	replan();
}

void AssetCreatorWindow::draw(const Assets& editorAssets)
{
	m_editorAssets = &editorAssets;
	if (!m_open) {
		m_focused = false;
		return;
	}
	const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(displaySize.x * 0.5f, displaySize.y * 0.5f), ImGuiCond_FirstUseEver,
	                        ImVec2(0.5f, 0.5f));
	ImGui::SetNextWindowSize(ImVec2(std::min(1400.f, displaySize.x - 40.f), std::min(860.f, displaySize.y - 40.f)),
	                         ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowBgAlpha(1.f); // the map behind would make the preview hard to read
	if (!ImGui::Begin("Asset Creator", &m_open, ImGuiWindowFlags_NoCollapse)) {
		m_focused = false;
		ImGui::End();
		return;
	}
	m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	const float spacing = ImGui::GetStyle().ItemSpacing.x;
	const ImVec2 available = ImGui::GetContentRegionAvail();
	const float topHeight = std::max(MINIMUM_TOP_HEIGHT, available.y - STAGING_LIST_HEIGHT - spacing);
	const float previewWidth = std::max(200.f, available.x - IMPORT_PANEL_WIDTH - CONFIG_PANEL_WIDTH - 2 * spacing);

	ImGui::BeginChild("import", ImVec2(IMPORT_PANEL_WIDTH, topHeight), ImGuiChildFlags_Borders);
	drawImportPanel();
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild("preview", ImVec2(previewWidth, topHeight), ImGuiChildFlags_Borders,
	                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
	drawPreviewToolbar();
	drawPreviewCanvas();
	ImGui::EndChild();
	ImGui::SameLine();
	ImGui::BeginChild("configuration", ImVec2(0, topHeight), ImGuiChildFlags_Borders);
	drawConfigPanel();
	ImGui::EndChild();
	ImGui::BeginChild("staging", ImVec2(0, 0), ImGuiChildFlags_Borders);
	drawStagingList();
	ImGui::EndChild();

	drawFileBrowserPopup();
	drawReportPopup();
	ImGui::End();
}

// ------------------------------------------------------------------ stage 1: import

void AssetCreatorWindow::drawImportPanel()
{
	ImGui::SeparatorText("Import image");
	drawImportForm();
	ImGui::SeparatorText("Project images");
	drawProjectImages();
}

void AssetCreatorWindow::drawImportForm()
{
	ImGui::TextDisabled("Image file on disk");
	ImGui::SetNextItemWidth(-1);
	ImGui::InputText("##source", m_sourcePath, sizeof(m_sourcePath));
	if (ImGui::Button("Browse...")) {
		if (hasNativeFileDialog()) {
			if (const auto picked = pickImageFile(m_browserDirectory)) {
				copyToBuffer(m_sourcePath, sizeof(m_sourcePath), picked->string());
				copyToBuffer(m_destinationName, sizeof(m_destinationName), picked->filename().string());
				m_browserDirectory = picked->parent_path();
			}
		} else {
			m_openBrowser = true;
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("File list...")) {
		m_openBrowser = true;
	}

	ImGui::TextDisabled("Destination folder (inside Assets/)");
	ImGui::SetNextItemWidth(-28);
	ImGui::InputText("##folder", m_destinationFolder, sizeof(m_destinationFolder));
	ImGui::SameLine();
	if (ImGui::BeginCombo("##folders", nullptr, ImGuiComboFlags_NoPreview | ImGuiComboFlags_PopupAlignLeft)) {
		for (const std::string& folder : m_assetFolders) {
			if (ImGui::Selectable(folder.c_str(), folder == m_destinationFolder)) {
				copyToBuffer(m_destinationFolder, sizeof(m_destinationFolder), folder);
			}
		}
		ImGui::EndCombo();
	}
	ImGui::TextDisabled("File name");
	ImGui::SetNextItemWidth(-1);
	ImGui::InputText("##name", m_destinationName, sizeof(m_destinationName));
	ImGui::BeginDisabled(m_sourcePath[0] == '\0');
	if (ImGui::Button("Import", ImVec2(-1, 0))) {
		importPickedImage();
	}
	ImGui::EndDisabled();
	ImGui::TextDisabled("The original file is never changed.");
	if (!m_importMessage.empty()) {
		ImGui::PushStyleColor(ImGuiCol_Text, m_importFailed ? ERROR_COLOR : SUCCESS_COLOR);
		ImGui::TextWrapped("%s", m_importMessage.c_str());
		ImGui::PopStyleColor();
	}
}

void AssetCreatorWindow::drawProjectImages()
{
	if (ImGui::SmallButton("Refresh")) {
		refreshProjectFolders();
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%zu images in Assets/", m_projectImages.size());
	ImGui::BeginChild("images", ImVec2(0, 0));
	const SourceImage* current = currentImage();
	for (const std::string& path : m_projectImages) {
		const bool selected = current && current->projectPath == path;
		if (ImGui::Selectable(path.c_str() + std::min(path.size(), std::string(ASSETS_FOLDER).size() + 1), selected)) {
			selectImage(path);
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("%s", path.c_str());
		}
	}
	ImGui::EndChild();
}

void AssetCreatorWindow::importPickedImage()
{
	ImageImportResult result;
	std::string error;
	if (!importImage(m_root, m_sourcePath, m_destinationFolder, m_destinationName, result, error)) {
		m_importFailed = true;
		m_importMessage = "Import failed: " + error;
		return;
	}
	m_importFailed = false;
	m_importMessage = (result.copied ? "Copied to " : "Using ") + result.projectPath + " (" +
	                  std::to_string(result.info.width) + "x" + std::to_string(result.info.height) + ")";
	refreshProjectFolders();
	selectImage(result.projectPath);
}

void AssetCreatorWindow::drawFileBrowserPopup()
{
	if (m_openBrowser) {
		ImGui::OpenPopup("Pick an image");
		copyToBuffer(m_browserPath, sizeof(m_browserPath), m_browserDirectory.string());
		m_openBrowser = false;
	}
	ImGui::SetNextWindowSize(ImVec2(560, 460), ImGuiCond_Appearing);
	if (!ImGui::BeginPopupModal("Pick an image")) {
		return;
	}
	ImGui::SetNextItemWidth(-110);
	if (ImGui::InputText("##path", m_browserPath, sizeof(m_browserPath), ImGuiInputTextFlags_EnterReturnsTrue)) {
		m_browserDirectory = m_browserPath;
	}
	ImGui::SameLine();
	if (ImGui::Button("Up") && m_browserDirectory.has_parent_path()) {
		m_browserDirectory = m_browserDirectory.parent_path();
		copyToBuffer(m_browserPath, sizeof(m_browserPath), m_browserDirectory.string());
	}
	ImGui::SameLine();
	if (ImGui::Button("Project")) {
		m_browserDirectory = m_root;
		copyToBuffer(m_browserPath, sizeof(m_browserPath), m_browserDirectory.string());
	}

	std::vector<std::filesystem::directory_entry> folders, images;
	std::error_code errorCode;
	for (const auto& entry : std::filesystem::directory_iterator(m_browserDirectory, errorCode)) {
		if (entry.is_directory(errorCode)) {
			folders.push_back(entry);
		} else if (hasSupportedImageExtension(entry.path())) {
			images.push_back(entry);
		}
	}
	const auto byName = [](const auto& first, const auto& second) { return first.path() < second.path(); };
	std::sort(folders.begin(), folders.end(), byName);
	std::sort(images.begin(), images.end(), byName);

	ImGui::BeginChild("entries", ImVec2(0, -ImGui::GetFrameHeightWithSpacing()), ImGuiChildFlags_Borders);
	if (errorCode) {
		ImGui::TextColored(ERROR_COLOR, "Cannot read the folder: %s", errorCode.message().c_str());
	}
	std::optional<std::filesystem::path> enter;
	for (const auto& folder : folders) {
		if (ImGui::Selectable(("[" + folder.path().filename().string() + "]").c_str())) {
			enter = folder.path();
		}
	}
	for (const auto& image : images) {
		if (ImGui::Selectable(image.path().filename().string().c_str())) {
			copyToBuffer(m_sourcePath, sizeof(m_sourcePath), image.path().string());
			copyToBuffer(m_destinationName, sizeof(m_destinationName), image.path().filename().string());
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::EndChild();
	if (enter) {
		m_browserDirectory = *enter;
		copyToBuffer(m_browserPath, sizeof(m_browserPath), m_browserDirectory.string());
	}
	if (ImGui::Button("Cancel")) {
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

// ------------------------------------------------------------------ images

bool AssetCreatorWindow::loadImage(const std::string& projectPath, std::string& error)
{
	if (findImage(projectPath)) {
		return true;
	}
	auto image = std::make_unique<SourceImage>();
	image->projectPath = projectPath;
	if (!inspectImage(m_root / projectPath, image->info, error)) {
		return false;
	}
	image->texture = std::make_unique<sf::Texture>();
	if (!image->texture->loadFromFile(m_root / projectPath)) {
		error = "cannot load the texture " + projectPath;
		return false;
	}
	m_images.push_back(std::move(image));
	return true;
}

void AssetCreatorWindow::selectImage(const std::string& projectPath)
{
	std::string error;
	if (!loadImage(projectPath, error)) {
		m_importFailed = true;
		m_importMessage = error;
		return;
	}
	for (size_t index = 0; index < m_images.size(); ++index) {
		if (m_images[index]->projectPath == projectPath) {
			m_currentImage = int(index);
		}
	}
	if (m_draft.imagePath != projectPath) {
		m_draft.imagePath = projectPath;
		m_fitRequested = true;
	}
}

AssetCreatorWindow::SourceImage* AssetCreatorWindow::currentImage()
{
	if (m_currentImage < 0 || m_currentImage >= int(m_images.size())) {
		return nullptr;
	}
	return m_images[size_t(m_currentImage)].get();
}

const AssetCreatorWindow::SourceImage* AssetCreatorWindow::findImage(const std::string& projectPath) const
{
	for (const auto& image : m_images) {
		if (image->projectPath == projectPath) {
			return image.get();
		}
	}
	return nullptr;
}

void AssetCreatorWindow::refreshProjectFolders()
{
	m_projectImages = projectImages(m_root);
	m_assetFolders = assetSubfolders(m_root);
}

void AssetCreatorWindow::refreshDiskAssets()
{
	m_diskError.clear();
	if (!m_diskFiles.load(m_root, m_diskError) && m_diskError.empty()) {
		m_diskError = "cannot read the asset files";
	}
}

PlanOptions AssetCreatorWindow::planOptions() const
{
	PlanOptions options;
	if (!m_editorAssets) {
		return options;
	}
	// item types created in the editor but not saved to their files yet
	for (const ItemType* itemType : m_editorAssets->items.all()) {
		if (!m_diskFiles.assets->items.get(itemType->id)) {
			options.reservedIds["items"].insert(itemType->id);
		}
	}
	return options;
}

void AssetCreatorWindow::replan()
{
	m_plan = m_committer.plan(m_staging, planOptions());
}

} // namespace g2d
