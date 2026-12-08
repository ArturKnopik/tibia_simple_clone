// ImGui panels: menu, toolbar, palette, item type editor, tile inspector and status bar.
#include <imgui-SFML.h>
#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <format>

#include "EditorApp.h"

namespace g2d {

namespace {

constexpr int TOOL_COUNT = 6;
const char* const kToolNames[TOOL_COUNT] = {"Brush (B)", "Erase (E)", "Select (S)", "Inspect (I)", "Spawn (P)", "Tile flags (F)"};
const char* const kLayerNames[] = {"ground", "border", "bottom", "common", "top"};
constexpr int LAYER_COUNT = 5;
const char* const kTransitionNames[] = {"none", "stairs", "ladder", "teleport", "mapchange", "floorchange"};
constexpr int TRANSITION_COUNT = 6;
constexpr float PALETTE_CELL = 44.f;

// Draws an item sprite through the raw ImGui API (UV-based); works across imgui-sfml versions.
void itemImage(const SpriteAtlas& atlas, const ItemType& t, float size) {
    const sf::Texture* tex = atlas.sheet(t.sprite.sheet);
    if (!tex) {
        ImGui::Dummy(ImVec2(size, size));
        return;
    }
    const sf::IntRect r = atlas.spriteRect(t);
    const sf::Vector2f ts(tex->getSize());
    ImGui::Image(ImTextureID(tex->getNativeHandle()), ImVec2(size, size), ImVec2(r.position.x / ts.x, r.position.y / ts.y),
                 ImVec2((r.position.x + r.size.x) / ts.x, (r.position.y + r.size.y) / ts.y));
}

// Text input bound to a std::string; returns true when edited.
template <size_t N>
bool inputString(const char* label, std::string& value) {
    char buf[N];
    std::snprintf(buf, sizeof(buf), "%s", value.c_str());
    if (!ImGui::InputText(label, buf, sizeof(buf))) {
        return false;
    }
    value = buf;
    return true;
}

std::string stackLabel(size_t index, const Item& it, const ItemType* ty) {
    return std::format("{}. [{}] {} #{}{}{}{}", index, ty ? itemKindName(ty->kind) : "?", ty ? ty->name : "?", it.typeId,
                       ty && ty->blocking ? " (block)" : "", it.transition ? " ->" : "", it.actionId ? " (A)" : "");
}

}  // namespace

void EditorApp::drawUi() {
    uiMenu();
    uiToolbar();
    uiPalette();
    uiItemTypeEditor();
    uiTileInspector();
    uiPopups();
    uiStatus();
}

// ------------------------------------------------------------------ menu

void EditorApp::uiMenu() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    uiFileMenu();
    uiEditMenu();
    uiViewMenu();
    uiMapMenu();
    ImGui::EndMainMenuBar();
}

void EditorApp::uiFileMenu() {
    if (!ImGui::BeginMenu("File")) {
        return;
    }
    if (ImGui::MenuItem("New...")) {
        openNewPopup_ = true;
    }
    if (ImGui::MenuItem("Open...")) {
        openOpenPopup_ = true;
    }
    if (ImGui::MenuItem("Save", "Ctrl+S")) {
        saveMap(false);
    }
    if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
        saveMap(true);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Quit")) {
        window_.close();
    }
    ImGui::EndMenu();
}

void EditorApp::uiEditMenu() {
    if (!ImGui::BeginMenu("Edit")) {
        return;
    }
    if (ImGui::MenuItem(("Undo " + doc_.undoLabel()).c_str(), "Ctrl+Z", false, doc_.canUndo())) {
        doc_.undo();
    }
    if (ImGui::MenuItem("Redo", "Ctrl+Y", false, doc_.canRedo())) {
        doc_.redo();
    }
    const TileRange s = selectionRange();
    if (ImGui::MenuItem("Copy", "Ctrl+C", false, hasSelection_)) {
        doc_.copy(s.x0, s.y0, s.x1, s.y1, floor_);
    }
    if (ImGui::MenuItem("Cut", "Ctrl+X", false, hasSelection_)) {
        doc_.cut(s.x0, s.y0, s.x1, s.y1, floor_);
    }
    ImGui::MenuItem("Paste at cursor", "Ctrl+V", false, false);
    if (ImGui::MenuItem("Delete selection", "Del", false, hasSelection_)) {
        doc_.erase(s.x0, s.y0, s.x1, s.y1, floor_);
    }
    ImGui::EndMenu();
}

void EditorApp::uiViewMenu() {
    if (!ImGui::BeginMenu("View")) {
        return;
    }
    ImGui::MenuItem("Grid", "G", &showGrid_);
    ImGui::MenuItem("Collision / PZ", nullptr, &showCollision_);
    ImGui::MenuItem("Transitions", nullptr, &showTransitions_);
    ImGui::MenuItem("Lower floor (z+1)", nullptr, &showLower_);
    ImGui::MenuItem("Upper floor (z-1)", nullptr, &showUpper_);
    ImGui::MenuItem("Stack depth", nullptr, &showOrder_);
    ImGui::EndMenu();
}

void EditorApp::uiMapMenu() {
    if (!ImGui::BeginMenu("Map")) {
        return;
    }
    if (ImGui::MenuItem("Properties / Resize...")) {
        requestPropertiesPopup();
    }
    if (ImGui::MenuItem("Validate")) {
        validation_ = doc_.validate();
        setMessage(validation_.empty() ? "Map is valid" : std::to_string(validation_.size()) + " problem(s)");
    }
    if (ImGui::MenuItem("Import tileset...")) {
        openImportPopup_ = true;
    }
    ImGui::EndMenu();
}

// Copies the current map properties into the popup buffers.
void EditorApp::requestPropertiesPopup() {
    openPropsPopup_ = true;
    newW_ = doc_.map.width;
    newH_ = doc_.map.height;
    std::snprintf(newId_, sizeof(newId_), "%s", doc_.map.id.c_str());
    std::snprintf(newName_, sizeof(newName_), "%s", doc_.map.name.c_str());
    std::snprintf(scriptBuf_, sizeof(scriptBuf_), "%s", doc_.map.script.c_str());
}

// ------------------------------------------------------------------ toolbar

void EditorApp::uiToolbar() {
    ImGui::SetNextWindowPos(ImVec2(300, 30), ImGuiCond_FirstUseEver);
    ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    uiToolButtons();
    ImGui::SetNextItemWidth(120);
    ImGui::SliderInt("Brush size", &brushSize_, 1, 9);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    if (ImGui::InputInt("Floor (PgUp/PgDn)", &floor_)) {
        floor_ = std::clamp(floor_, 0, MAX_Z);
    }
    if (tool_ == Tool::Flags) {
        uiFlagBrush();
    }
    uiViewToggles();
    ImGui::End();
}

void EditorApp::uiToolButtons() {
    for (int i = 0; i < TOOL_COUNT; ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        if (ImGui::RadioButton(kToolNames[i], tool_ == Tool(i))) {
            tool_ = Tool(i);
        }
    }
}

void EditorApp::uiFlagBrush() {
    int f = flagBrush_;
    ImGui::RadioButton("Protection zone", &f, TILE_PROTECTION_ZONE);
    ImGui::SameLine();
    ImGui::RadioButton("No logout", &f, TILE_NO_LOGOUT);
    ImGui::SameLine();
    ImGui::RadioButton("Invisible wall", &f, TILE_BLOCK_PATH);
    flagBrush_ = uint8_t(f);
    ImGui::TextDisabled("Left: set flag, right: clear flag");
}

void EditorApp::uiViewToggles() {
    ImGui::Checkbox("Collision", &showCollision_);
    ImGui::SameLine();
    ImGui::Checkbox("Transitions", &showTransitions_);
    ImGui::SameLine();
    ImGui::Checkbox("Lower floor", &showLower_);
    ImGui::SameLine();
    ImGui::Checkbox("Upper floor", &showUpper_);
    ImGui::SameLine();
    ImGui::Checkbox("Stack depth", &showOrder_);
}

// ------------------------------------------------------------------ palette

void EditorApp::uiPalette() {
    ImGui::SetNextWindowPos(ImVec2(0, 30), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(290, 470), ImGuiCond_FirstUseEver);
    ImGui::Begin("Palette");
    const char* kinds[] = {"all", "ground", "border", "bottom", "common", "top"};
    int k = paletteKind_ + 1;
    ImGui::SetNextItemWidth(100);
    if (ImGui::Combo("Kind", &k, kinds, LAYER_COUNT + 1)) {
        paletteKind_ = k - 1;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    ImGui::InputText("Search", search_, sizeof(search_));
    ImGui::BeginChild("items");
    const int perRow = std::max(1, int(ImGui::GetContentRegionAvail().x / PALETTE_CELL));
    int shown = 0;
    for (const ItemType* t : types_.all()) {
        if (paletteMatches(*t)) {
            uiPaletteItem(*t, shown++, perRow);
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

bool EditorApp::paletteMatches(const ItemType& t) const {
    if (paletteKind_ >= 0 && int(t.kind) != paletteKind_) {
        return false;
    }
    return search_[0] == '\0' || t.name.find(search_) != std::string::npos;
}

void EditorApp::uiPaletteItem(const ItemType& t, int index, int perRow) {
    if (index % perRow != 0) {
        ImGui::SameLine();
    }
    const sf::Color frame = t.id == brushItem_ ? sf::Color(255, 200, 0) : sf::Color(50, 50, 60);
    if (ImGui::ImageButton(("##it" + std::to_string(t.id)).c_str(), itemSprite(t), {32, 32}, frame)) {
        brushItem_ = t.id;
        tool_ = Tool::Brush;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("#%d %s [%s]%s", t.id, t.name.c_str(), itemKindName(t.kind), t.blocking ? " blocking" : "");
    }
}

// ------------------------------------------------------------------ item type editor

void EditorApp::uiItemTypeEditor() {
    ImGui::SetNextWindowPos(ImVec2(0, 505), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(290, 360), ImGuiCond_FirstUseEver);
    ImGui::Begin("Item type");
    if (ItemType* t = types_.getMutable(brushItem_)) {
        uiItemTypeFields(*t);
    }
    uiItemTypeButtons();
    ImGui::End();
}

void EditorApp::uiItemTypeFields(ItemType& t) {
    itemImage(atlas_, t, 48);
    ImGui::SameLine();
    ImGui::Text("ID %d", t.id);
    inputString<64>("Name", t.name);
    int kind = int(t.kind);
    if (ImGui::Combo("Layer", &kind, kLayerNames, LAYER_COUNT)) {
        t.kind = ItemKind(kind);
    }
    uiSheetCombo(t);
    if (ImGui::InputInt("Sprite", &t.sprite.index)) {
        t.sprite.index = std::clamp(t.sprite.index, 0, std::max(0, atlas_.cellCount(t.sprite.sheet) - 1));
    }
    if (ImGui::InputInt("Frames", &t.sprite.frames)) {
        t.sprite.frames = std::clamp(t.sprite.frames, 1, 16);
    }
    if (ImGui::InputInt("Frame ms", &t.sprite.frameMs)) {
        t.sprite.frameMs = std::max(16, t.sprite.frameMs);
    }
    ImGui::Checkbox("Blocking (collision)", &t.blocking);
    ImGui::Checkbox("Movable", &t.movable);
    ImGui::Checkbox("Stackable", &t.stackable);
    ImGui::SliderInt("Elevation px", &t.elevation, 0, 24);
    ImGui::TextDisabled("File: Data/%s", t.file.empty() ? "items.json" : t.file.c_str());
}

void EditorApp::uiSheetCombo(ItemType& t) {
    std::vector<const char*> names;
    int current = 0;
    for (const auto& [name, path] : types_.sheets) {
        if (name == t.sprite.sheet) {
            current = int(names.size());
        }
        names.push_back(name.c_str());
    }
    if (!names.empty() && ImGui::Combo("Sheet", &current, names.data(), int(names.size()))) {
        t.sprite.sheet = names[current];
    }
}

void EditorApp::uiItemTypeButtons() {
    if (ImGui::Button("New type")) {
        ItemType nt;
        nt.id = types_.nextFreeId();
        nt.name = "new item";
        nt.sprite.sheet = types_.sheets.empty() ? "" : types_.sheets.begin()->first;
        // same sub-file as the selected type, so related types stay together
        const ItemType* selected = types_.get(brushItem_);
        nt.file = selected && !selected->file.empty() ? selected->file : "items/new.json";
        types_.add(nt);
        brushItem_ = nt.id;
    }
    ImGui::SameLine();
    if (ImGui::Button("Save items.json")) {
        const bool ok = types_.save(root_ / "Data" / "items.json");
        setMessage(ok ? "items.json saved (restart server/client to apply)" : "items.json save failed");
    }
}

// ------------------------------------------------------------------ tile inspector

void EditorApp::uiTileInspector() {
    ImGui::SetNextWindowPos(ImVec2(1230, 30), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(365, 600), ImGuiCond_FirstUseEver);
    ImGui::Begin("Tile inspector");
    if (selectedTile_) {
        uiTileDetails(*selectedTile_);
    } else {
        ImGui::TextWrapped("Use the Inspect tool (I) and click a tile to see its item stack, render order, collision and transitions.");
    }
    uiValidation();
    ImGui::End();
}

void EditorApp::uiTileDetails(const Position& p) {
    ImGui::Text("Tile %d,%d,%d", p.x, p.y, p.z);
    const Tile* t = doc_.map.getTile(p);
    if (!t) {
        ImGui::TextDisabled("(empty)");
        if (ImGui::Button("Add brush item here")) {
            doc_.placeItem(p, Item(brushItem_));
        }
        return;
    }
    ImGui::Text("Walkable: %s   Ground: %s", t->isWalkable(types_) ? "yes" : "NO", t->hasGround(types_) ? "yes" : "no");
    uiTileFlags(p, *t);
    uiStackList(*t);
    uiStackButtons(p);
    uiItemProperties(p);
}

void EditorApp::uiTileFlags(const Position& p, const Tile& t) {
    int flags = t.flags;
    bool changed = ImGui::CheckboxFlags("PZ", &flags, TILE_PROTECTION_ZONE);
    ImGui::SameLine();
    changed |= ImGui::CheckboxFlags("No logout", &flags, TILE_NO_LOGOUT);
    ImGui::SameLine();
    changed |= ImGui::CheckboxFlags("Invisible wall", &flags, TILE_BLOCK_PATH);
    if (changed) {
        doc_.setFlags(p, uint8_t(flags));
    }
}

void EditorApp::uiStackList(const Tile& t) {
    ImGui::SeparatorText("Stack (render order: bottom -> top)");
    for (size_t i = 0; i < t.items().size(); ++i) {
        const Item& it = t.items()[i];
        const ItemType* ty = types_.get(it.typeId);
        ImGui::PushID(int(i));
        if (ty) {
            itemImage(atlas_, *ty, 20);
            ImGui::SameLine();
        }
        if (ImGui::Selectable(stackLabel(i, it, ty).c_str(), selectedItem_ == int(i))) {
            selectedItem_ = int(i);
        }
        ImGui::PopID();
    }
    if (selectedItem_ >= int(t.items().size())) {
        selectedItem_ = -1;
    }
}

void EditorApp::uiStackButtons(const Position& p) {
    if (selectedItem_ >= 0) {
        if (ImGui::Button("Up") && doc_.shiftItem(p, selectedItem_, 1)) {
            ++selectedItem_;
        }
        ImGui::SameLine();
        if (ImGui::Button("Down") && doc_.shiftItem(p, selectedItem_, -1)) {
            --selectedItem_;
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            doc_.removeItemAt(p, selectedItem_);
            selectedItem_ = -1;
        }
    }
    if (ImGui::Button("Add brush item here")) {
        doc_.placeItem(p, Item(brushItem_));
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear tile")) {
        doc_.clearTile(p);
        selectedItem_ = -1;
    }
}

// Edits a copy of the selected item and writes it back (one undo step) when anything changed.
void EditorApp::uiItemProperties(const Position& p) {
    const Tile* t = doc_.map.getTile(p);  // re-read: the stack buttons may have changed the tile
    if (!t || selectedItem_ < 0 || size_t(selectedItem_) >= t->items().size()) {
        return;
    }
    ImGui::SeparatorText("Item properties");
    Item it = t->items()[selectedItem_];
    bool modified = false;
    int count = it.count, actionId = it.actionId;
    if (ImGui::InputInt("Count", &count)) {
        it.count = uint8_t(std::clamp(count, 1, 255));
        modified = true;
    }
    if (ImGui::InputInt("Action id (Lua)", &actionId)) {
        it.actionId = uint16_t(std::clamp(actionId, 0, 65535));
        modified = true;
    }
    modified |= uiTransitionEditor(p, it);
    modified |= uiCustomProperties(it);
    if (modified) {
        doc_.replaceItem(p, selectedItem_, it);
    }
}

bool EditorApp::uiTransitionEditor(const Position& p, Item& it) {
    bool modified = false;
    int type = it.transition ? int(it.transition->type) : 0;
    if (ImGui::Combo("Transition", &type, kTransitionNames, TRANSITION_COUNT)) {
        if (type == 0) {
            it.transition.reset();
        } else {
            if (!it.transition) {
                it.transition = Transition{TransitionType::None, p, ""};
            }
            it.transition->type = TransitionType(type);
        }
        modified = true;
    }
    if (it.transition) {
        modified |= uiTransitionDestination(*it.transition);
    }
    return modified;
}

bool EditorApp::uiTransitionDestination(Transition& tr) {
    bool modified = false;
    int d[3] = {tr.dest.x, tr.dest.y, tr.dest.z};
    if (ImGui::InputInt3("Destination", d)) {
        tr.dest = {uint16_t(std::clamp(d[0], 0, 65535)), uint16_t(std::clamp(d[1], 0, 65535)), uint8_t(std::clamp(d[2], 0, MAX_Z))};
        modified = true;
    }
    modified |= inputString<64>("Dest map (empty=this)", tr.destMap);
    if (ImGui::Button(pickingDest_ ? "Click a tile on the map..." : "Pick destination on map")) {
        pickingDest_ = true;
    }
    ImGui::SameLine();
    const bool sameMap = tr.destMap.empty() || tr.destMap == doc_.map.id;
    if (ImGui::Button("Go to dest") && sameMap) {
        floor_ = tr.dest.z;
        centerOn(tr.dest);
    }
    return modified;
}

bool EditorApp::uiCustomProperties(Item& it) {
    ImGui::SeparatorText("Custom properties");
    bool modified = false;
    for (size_t i = 0; i < it.props.size(); ++i) {
        ImGui::PushID(int(1000 + i));
        ImGui::SetNextItemWidth(90);
        modified |= inputString<64>("##k", it.props[i].first);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150);
        modified |= inputString<128>("##v", it.props[i].second);
        ImGui::SameLine();
        const bool remove = ImGui::SmallButton("x");
        ImGui::PopID();
        if (remove) {
            it.props.erase(it.props.begin() + std::ptrdiff_t(i));
            return true;
        }
    }
    if (ImGui::SmallButton("+ property")) {
        it.props.emplace_back("key", "value");
        modified = true;
    }
    return modified;
}

void EditorApp::uiValidation() {
    if (validation_.empty()) {
        return;
    }
    ImGui::SeparatorText("Validation");
    for (const auto& v : validation_) {
        ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", v.c_str());
    }
}

// ------------------------------------------------------------------ status bar

void EditorApp::uiStatus() {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(0, ds.y - 28));
    ImGui::SetNextWindowSize(ImVec2(ds.x, 28));
    ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
    const auto p = mouseTile();
    const std::string tile = p ? p->str() : "-";
    const char* message = messageTime_.getElapsedTime().asSeconds() < 6 ? message_.c_str() : "";
    ImGui::Text("%s%s | %s (%dx%d) | floor %d | %s | zoom %.2f | tile %s | tiles %zu | %s", doc_.map.name.c_str(), doc_.dirty ? " *" : "",
                doc_.map.id.c_str(), doc_.map.width, doc_.map.height, floor_, kToolNames[int(tool_)], zoom_, tile.c_str(),
                doc_.map.tileCount(), message);
    ImGui::End();
}

}  // namespace g2d
