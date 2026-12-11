// The editor's side of the Asset Creator: opening it and taking committed assets into the open editor.
#include "EditorApp.h"

#include <format>

namespace g2d {

void EditorApp::openAssetCreator()
{
	if (!m_assetCreator.onCommitted) {
		m_assetCreator.onCommitted = [this](const CommitReport& report) { assetsCommitted(report); };
		m_assetCreator.onRestored = [this](const CommitReport& report) { assetCommitRestored(report); };
	}
	m_assetCreator.open();
}

// The commit wrote the asset files; the editor keeps its own copy of the item types and sheets (and "Save assets"
// writes that copy back), so the committed items and sheets are copied into it. Item types edited in the editor
// keep their edits; only the sprite of an extended item comes from the file.
void EditorApp::assetsCommitted(const CommitReport& report)
{
	AssetFiles saved;
	std::string error;
	if (!saved.load(m_root, error)) {
		setMessage("Assets committed, but reading them back failed: " + error);
		return;
	}
	for (const auto& [name, path] : saved.assets->sheets) {
		if (m_assets.sheets.contains(name)) {
			continue;
		}
		m_assets.sheets[name] = path;
		m_assets.sheetFiles[name] = saved.assets->sheetFiles.at(name);
		if (!m_atlas.loadSheet(name, m_root / path, error)) {
			setMessage("Cannot load the new sheet " + name + ": " + error);
		}
	}
	const auto takeItem = [&](const AssetChange& change) {
		const ItemType* committed = change.kind == "items" ? saved.assets->items.get(uint16_t(change.id)) : nullptr;
		if (!committed) {
			return;
		}
		if (ItemType* inEditor = m_types.getMutable(committed->id)) {
			inEditor->sprite = committed->sprite;
		} else {
			m_types.add(*committed);
		}
	};
	for (const AssetChange& change : report.created) {
		takeItem(change);
	}
	for (const AssetChange& change : report.extended) {
		takeItem(change);
	}
	spritesEdited();
	setMessage(std::format("Asset Creator: {} created, {} extended, {} skipped (restart server/client to apply)",
	                       report.created.size(), report.extended.size(), report.skipped.size()));
}

void EditorApp::assetCommitRestored(const CommitReport& report)
{
	AssetFiles saved;
	std::string error;
	if (!saved.load(m_root, error)) {
		setMessage("Restored, but reading the asset files failed: " + error);
		return;
	}
	for (const AssetChange& change : report.created) {
		if (change.kind == "items" && !saved.assets->items.get(uint16_t(change.id))) {
			m_types.remove(uint16_t(change.id));
		}
	}
	for (const AssetChange& change : report.extended) {
		ItemType* inEditor = change.kind == "items" ? m_types.getMutable(uint16_t(change.id)) : nullptr;
		if (const ItemType* restored = inEditor ? saved.assets->items.get(uint16_t(change.id)) : nullptr) {
			inEditor->sprite = restored->sprite;
		}
	}
	for (auto sheet = m_assets.sheets.begin(); sheet != m_assets.sheets.end();) {
		if (!saved.assets->sheets.contains(sheet->first)) {
			m_assets.sheetFiles.erase(sheet->first);
			sheet = m_assets.sheets.erase(sheet);
		} else {
			++sheet;
		}
	}
	spritesEdited();
	setMessage("Asset Creator: the commit was undone");
}

} // namespace g2d
