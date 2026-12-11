#pragma once
#include "AssetCreator/AssetCommitter.h"
#include "AssetCreator/AssetDraft.h"
#include "AssetCreator/AssetKinds.h"
#include "AssetCreator/ImageImport.h"
#include "AssetCreator/SelectionTool.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct ImVec2;

namespace g2d {

// The Asset Creator window of the map editor: import an image into Assets/, select sprite frames on it, configure
// assets of any registered kind, collect them in a staging list and commit the list to the asset files.
//
// The window only draws and collects input; importing (ImageImport), the selection geometry (SelectionTool), the
// asset types (AssetKindRegistry) and validation and saving (AssetCommitter) live in map_editor_core.
class AssetCreatorWindow
{
public:
	AssetCreatorWindow(std::filesystem::path root, const AssetKindRegistry& kinds);

	void open();
	void showImage(const std::string& projectPath) { selectImage(projectPath); }
	bool isOpen() const { return m_open; }
	bool hasFocus() const { return m_open && m_focused; } // the editor's single-key shortcuts pause meanwhile

	// `editorAssets`: the editor's definitions; ids it has that are not saved yet cannot be taken by new assets.
	void draw(const Assets& editorAssets);

	std::function<void(const CommitReport&)> onCommitted; // after a successful commit
	std::function<void(const CommitReport&)> onRestored;  // after a commit was undone from its backup

private:
	struct SourceImage
	{
		std::string projectPath;
		ImageInfo info;
		std::unique_ptr<sf::Texture> texture;
	};

	// --- main window, image import and file picking (AssetCreatorWindow.cpp)
	void drawImportPanel();
	void drawImportForm();
	void drawProjectImages();
	void drawFileBrowserPopup();
	void importPickedImage();
	bool loadImage(const std::string& projectPath, std::string& error);
	void selectImage(const std::string& projectPath);
	SourceImage* currentImage();
	const SourceImage* findImage(const std::string& projectPath) const;
	void refreshProjectFolders();
	void refreshDiskAssets();
	void replan();
	PlanOptions planOptions() const;

	// --- preview canvas with the selection (AssetCreatorCanvas.cpp)
	void drawPreviewToolbar();
	void drawPreviewCanvas();
	void handleCanvasInput(const ImVec2& origin, const ImVec2& area, const SourceImage& image);
	void drawCanvasOverlay(const ImVec2& imageOrigin, const SourceImage& image);
	void fitImage(const ImVec2& area, const SourceImage& image);
	void nudgeSelection(int deltaX, int deltaY);
	void drawFramePreview(float boxSize);

	// --- asset configuration, staging list and commit report (AssetCreatorPanels.cpp)
	void drawConfigPanel();
	void drawKindCombo();
	void drawIdField();
	void drawTargetFile();
	void drawSelectionFields();
	void drawFrameFields();
	void drawProperties();
	void drawDraftButtons();
	void drawStagingList();
	void drawStagingRow(size_t index);
	void drawEntryDetails();
	void drawCommitBar();
	void drawReportPopup();
	void setKind(const std::string& kindKey);
	void addDraftToList();
	void startEditing(size_t index);
	void commitList();
	const AssetKind* currentKind() const { return m_kinds.find(m_draft.kind); }
	std::optional<int> suggestedId(const std::string& kindKey) const;

	std::filesystem::path m_root;
	const AssetKindRegistry& m_kinds;
	AssetCommitter m_committer;
	const Assets* m_editorAssets = nullptr;
	AssetFiles m_diskFiles; // the asset files as saved, for id lookups
	std::string m_diskError;
	bool m_open = false;
	bool m_focused = false;
	bool m_firstOpen = true;

	// import
	char m_sourcePath[512] = "";
	char m_destinationFolder[128] = "Imported";
	char m_destinationName[128] = "";
	std::string m_importMessage;
	bool m_importFailed = false;
	std::vector<std::string> m_projectImages;
	std::vector<std::string> m_assetFolders;
	std::filesystem::path m_browserDirectory;
	char m_browserPath[512] = "";
	bool m_openBrowser = false;
	std::vector<std::unique_ptr<SourceImage>> m_images;
	int m_currentImage = -1;

	// preview
	float m_zoom = 2.f;
	float m_panX = 0.f, m_panY = 0.f;
	bool m_fitRequested = true;
	bool m_showGrid = true;
	bool m_snapToGrid = true;
	int m_gridSize = 32;
	SelectionTool m_selectionTool;
	sf::Clock m_previewClock;

	// the asset being configured
	AssetDraft m_draft;
	std::optional<size_t> m_editingIndex;
	bool m_advanceAfterAdd = true;

	// staging list
	std::vector<AssetDraft> m_staging;
	CommitPlan m_plan;
	std::optional<size_t> m_selectedEntry;

	// commit report
	std::optional<CommitReport> m_report;
	bool m_openReport = false;
	bool m_reportRestored = false;
	std::string m_restoreMessage;
};

} // namespace g2d
