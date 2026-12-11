// Modal dialogs: new map, open, save as, map properties and tileset import.
#include "EditorApp.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <imgui.h>

namespace g2d {

namespace {

constexpr int MAX_INITIAL_FILL_SIZE = 4096; // tiles per side filled with ground in a new map
constexpr int PIXEL_SAMPLE_STEP = 2;

// Draws OK/Cancel-style buttons: returns true when `action` was pressed; Cancel closes the popup.
bool actionButtons(const char* action)
{
	const bool pressed = ImGui::Button(action);
	ImGui::SameLine();
	if (ImGui::Button("Cancel")) {
		ImGui::CloseCurrentPopup();
	}
	return pressed;
}

void openIfRequested(bool& request, const char* name)
{
	if (request) {
		ImGui::OpenPopup(name);
		request = false;
	}
}

uint16_t clampMapSize(int value) { return uint16_t(std::clamp(value, 1, MAX_INITIAL_FILL_SIZE)); }

// True when the sheet cell has at least one visible pixel (sampled every other pixel).
bool cellHasPixels(const sf::Image& image, const sf::IntRect& rectangle)
{
	for (int y = 0; y < rectangle.size.y; y += PIXEL_SAMPLE_STEP) {
		for (int x = 0; x < rectangle.size.x; x += PIXEL_SAMPLE_STEP) {
			if (image.getPixel({unsigned(rectangle.position.x + x), unsigned(rectangle.position.y + y)}).a > 0) {
				return true;
			}
		}
	}
	return false;
}

} // namespace

void EditorApp::uiPopups()
{
	openRequestedPopups();
	popupNewMap();
	popupOpenMap();
	popupSaveAs();
	popupProperties();
	popupImport();
}

void EditorApp::openRequestedPopups()
{
	openIfRequested(m_openNewPopup, "New map");
	openIfRequested(m_openOpenPopup, "Open map");
	openIfRequested(m_openPropertiesPopup, "Map properties");
	openIfRequested(m_openImportPopup, "Import tileset");
	openIfRequested(m_openSaveAsPopup, "Save map as");
}

void EditorApp::popupNewMap()
{
	if (!ImGui::BeginPopupModal("New map", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	ImGui::InputText("Id", m_newMapId, sizeof(m_newMapId));
	ImGui::InputText("Name", m_newMapName, sizeof(m_newMapName));
	ImGui::InputInt("Ground width", &m_newMapWidth);
	ImGui::InputInt("Ground height", &m_newMapHeight);
	ImGui::InputInt("Floor", &m_newMapFloor);
	ImGui::InputInt("Fill ground id (0 = none)", &m_newMapGround);
	if (actionButtons("Create")) {
		m_document.newMap(m_newMapId, m_newMapName, clampMapSize(m_newMapWidth), clampMapSize(m_newMapHeight),
		                  uint16_t(std::max(0, m_newMapGround)), uint8_t(std::clamp(m_newMapFloor, 0, MAX_Z)));
		m_floor = m_document.map.spawn.z;
		centerOn(m_document.map.spawn);
		m_selectedTile.reset();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorApp::popupOpenMap()
{
	if (!ImGui::BeginPopupModal("Open map", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	std::error_code errorCode;
	for (const auto& entry : std::filesystem::directory_iterator(m_root / "Maps", errorCode)) {
		if (entry.path().extension() == ".json" && ImGui::Selectable(entry.path().filename().string().c_str())) {
			openMap(entry.path());
			ImGui::CloseCurrentPopup();
		}
	}
	ImGui::InputText("Path", m_pathInput, sizeof(m_pathInput));
	if (actionButtons("Open path")) {
		openMap(m_pathInput);
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorApp::popupSaveAs()
{
	if (!ImGui::BeginPopupModal("Save map as", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	ImGui::InputText("Path (relative to project)", m_pathInput, sizeof(m_pathInput));
	if (actionButtons("Save")) {
		std::string error;
		const auto full = m_root / m_pathInput;
		if (m_document.save(full, error)) {
			setMessage("Saved " + full.string() + " (add it to Server/config/server.json maps)");
		} else {
			setMessage("Save failed: " + error);
		}
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorApp::popupProperties()
{
	if (!ImGui::BeginPopupModal("Map properties", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	ImGui::InputText("Id", m_newMapId, sizeof(m_newMapId));
	ImGui::InputText("Name", m_newMapName, sizeof(m_newMapName));
	ImGui::Text("Permanent chunks: %zu (Map > Toggle permanent chunk, K)", m_document.map.permanentChunks().size());
	ImGui::Text("Spawn %s (Spawn tool: P)", m_document.map.spawn.str().c_str());
	if (actionButtons("Apply")) {
		m_document.map.id = m_newMapId;
		m_document.map.name = m_newMapName;
		m_document.dirty = true;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorApp::popupImport()
{
	if (!ImGui::BeginPopupModal("Import tileset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		return;
	}
	ImGui::TextWrapped("Registers a PNG sheet (32x32 cells) and creates one item type per non-empty cell.");
	ImGui::InputText("PNG path (relative)", m_importPath, sizeof(m_importPath));
	ImGui::InputText("Sheet name", m_importSheet, sizeof(m_importSheet));
	const char* kinds[] = {"ground", "border", "bottom", "common", "top"};
	ImGui::Combo("Layer for new items", &m_importKind, kinds, 5);
	if (actionButtons("Import")) {
		importTileset();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

void EditorApp::importTileset()
{
	std::string error;
	const std::string sheetName =
	    m_importSheet[0] ? m_importSheet : std::filesystem::path(m_importPath).stem().string();
	sf::Image image;
	if (!m_atlas.loadSheet(sheetName, m_root / m_importPath, error) || !image.loadFromFile(m_root / m_importPath)) {
		setMessage("Import failed: " + (error.empty() ? std::string("cannot read image") : error));
		return;
	}
	m_assets.sheets[sheetName] = m_importPath;
	const int created = createTypesFromSheet(sheetName, image);
	spritesEdited();
	setMessage(std::format("Imported {} item types from {} (Save assets to keep)", created, sheetName));
}

// One new item type per non-empty cell of the sheet; returns how many were created.
int EditorApp::createTypesFromSheet(const std::string& sheetName, const sf::Image& image)
{
	std::string fileStem = sheetName;
	for (char& character : fileStem) {
		if (!std::isalnum(static_cast<unsigned char>(character)) && character != '_' && character != '-') {
			character = '_';
		}
	}
	int created = 0;
	for (int cell = 0; cell < m_atlas.cellCount(sheetName); ++cell) {
		if (!cellHasPixels(image, m_atlas.cellRect(sheetName, cell))) {
			continue;
		}
		ItemType itemType;
		itemType.id = m_types.nextFreeId();
		itemType.name = sheetName + " " + std::to_string(cell);
		itemType.kind = ItemKind(m_importKind);
		const sf::IntRect cellRectangle = m_atlas.cellRect(sheetName, cell);
		itemType.sprite = m_assets.defaultSprite();
		itemType.sprite.sheet = sheetName;
		itemType.sprite.frames = {SpriteFrame{cellRectangle.position.x, cellRectangle.position.y}};
		itemType.file = "items/" + fileStem + ".json"; // one sub-file per imported tileset
		m_types.add(itemType);
		++created;
	}
	return created;
}

} // namespace g2d
