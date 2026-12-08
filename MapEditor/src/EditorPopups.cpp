// Modal dialogs: new map, open, save as, map properties and tileset import.
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <format>

#include "EditorApp.h"

namespace g2d {

namespace {

constexpr int MAX_MAP_SIZE = 4096;
constexpr int PIXEL_SAMPLE_STEP = 2;

// Draws OK/Cancel-style buttons: returns true when `action` was pressed; Cancel closes the popup.
bool actionButtons(const char* action) {
    const bool pressed = ImGui::Button(action);
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        ImGui::CloseCurrentPopup();
    }
    return pressed;
}

void openIfRequested(bool& request, const char* name) {
    if (request) {
        ImGui::OpenPopup(name);
        request = false;
    }
}

uint16_t clampMapSize(int v) {
    return uint16_t(std::clamp(v, 1, MAX_MAP_SIZE));
}

// True when the sheet cell has at least one visible pixel (sampled every other pixel).
bool cellHasPixels(const sf::Image& img, const sf::IntRect& r) {
    for (int y = 0; y < r.size.y; y += PIXEL_SAMPLE_STEP) {
        for (int x = 0; x < r.size.x; x += PIXEL_SAMPLE_STEP) {
            if (img.getPixel({unsigned(r.position.x + x), unsigned(r.position.y + y)}).a > 0) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

void EditorApp::uiPopups() {
    openRequestedPopups();
    popupNewMap();
    popupOpenMap();
    popupSaveAs();
    popupProperties();
    popupImport();
}

void EditorApp::openRequestedPopups() {
    openIfRequested(openNewPopup_, "New map");
    openIfRequested(openOpenPopup_, "Open map");
    openIfRequested(openPropsPopup_, "Map properties");
    openIfRequested(openImportPopup_, "Import tileset");
    openIfRequested(openSaveAsPopup_, "Save map as");
}

void EditorApp::popupNewMap() {
    if (!ImGui::BeginPopupModal("New map", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::InputText("Id", newId_, sizeof(newId_));
    ImGui::InputText("Name", newName_, sizeof(newName_));
    ImGui::InputInt("Width", &newW_);
    ImGui::InputInt("Height", &newH_);
    ImGui::InputInt("Floor", &newZ_);
    ImGui::InputInt("Fill ground id (0 = none)", &newGround_);
    if (actionButtons("Create")) {
        doc_.newMap(newId_, newName_, clampMapSize(newW_), clampMapSize(newH_), uint16_t(std::max(0, newGround_)),
                    uint8_t(std::clamp(newZ_, 0, MAX_Z)));
        floor_ = doc_.map.spawn.z;
        centerOn(doc_.map.spawn);
        selectedTile_.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::popupOpenMap() {
    if (!ImGui::BeginPopupModal("Open map", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(root_ / "Maps", ec)) {
        if (e.path().extension() == ".json" && ImGui::Selectable(e.path().filename().string().c_str())) {
            openMap(e.path());
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::InputText("Path", pathBuf_, sizeof(pathBuf_));
    if (actionButtons("Open path")) {
        openMap(pathBuf_);
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::popupSaveAs() {
    if (!ImGui::BeginPopupModal("Save map as", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::InputText("Path (relative to project)", pathBuf_, sizeof(pathBuf_));
    if (actionButtons("Save")) {
        std::string err;
        const auto full = root_ / pathBuf_;
        if (doc_.save(full, err)) {
            setMessage("Saved " + full.string() + " (add it to Server/config/server.json maps)");
        } else {
            setMessage("Save failed: " + err);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::popupProperties() {
    if (!ImGui::BeginPopupModal("Map properties", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::InputText("Id", newId_, sizeof(newId_));
    ImGui::InputText("Name", newName_, sizeof(newName_));
    ImGui::InputText("Lua script (Lua/scripts/...)", scriptBuf_, sizeof(scriptBuf_));
    ImGui::InputInt("Width", &newW_);
    ImGui::InputInt("Height", &newH_);
    ImGui::Text("Spawn %s (Spawn tool: P)", doc_.map.spawn.str().c_str());
    if (actionButtons("Apply")) {
        doc_.map.id = newId_;
        doc_.map.name = newName_;
        doc_.map.script = scriptBuf_;
        if (newW_ != doc_.map.width || newH_ != doc_.map.height) {
            doc_.resize(clampMapSize(newW_), clampMapSize(newH_));
        }
        doc_.dirty = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::popupImport() {
    if (!ImGui::BeginPopupModal("Import tileset", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    ImGui::TextWrapped("Registers a PNG sheet (32x32 cells) and creates one item type per non-empty cell.");
    ImGui::InputText("PNG path (relative)", importPath_, sizeof(importPath_));
    ImGui::InputText("Sheet name", importSheet_, sizeof(importSheet_));
    const char* kinds[] = {"ground", "border", "bottom", "common", "top"};
    ImGui::Combo("Layer for new items", &importKind_, kinds, 5);
    if (actionButtons("Import")) {
        importTileset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void EditorApp::importTileset() {
    std::string err;
    const std::string sheetName = importSheet_[0] ? importSheet_ : std::filesystem::path(importPath_).stem().string();
    sf::Image img;
    if (!atlas_.loadSheet(sheetName, root_ / importPath_, err) || !img.loadFromFile(root_ / importPath_)) {
        setMessage("Import failed: " + (err.empty() ? std::string("cannot read image") : err));
        return;
    }
    types_.sheets[sheetName] = importPath_;
    const int created = createTypesFromSheet(sheetName, img);
    setMessage(std::format("Imported {} item types from {} (Save items.json to keep)", created, sheetName));
}

// One new item type per non-empty cell of the sheet; returns how many were created.
int EditorApp::createTypesFromSheet(const std::string& sheetName, const sf::Image& img) {
    std::string fileStem = sheetName;
    for (char& ch : fileStem) {
        if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_' && ch != '-') {
            ch = '_';
        }
    }
    int created = 0;
    for (int c = 0; c < atlas_.cellCount(sheetName); ++c) {
        if (!cellHasPixels(img, atlas_.cellRect(sheetName, c))) {
            continue;
        }
        ItemType nt;
        nt.id = types_.nextFreeId();
        nt.name = sheetName + " " + std::to_string(c);
        nt.kind = ItemKind(importKind_);
        nt.sprite = {sheetName, c, 1, 250};
        nt.file = "items/" + fileStem + ".json";  // one sub-file per imported tileset
        types_.add(nt);
        ++created;
    }
    return created;
}

}  // namespace g2d
