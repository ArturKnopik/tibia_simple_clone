// ImGui panels: menu, toolbar, palette, item type editor, tile inspector and status bar.
#include "EditorApp.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <imgui-SFML.h>
#include <imgui.h>

namespace g2d {

namespace {

constexpr int TOOL_COUNT = 6;
const char* const kToolNames[TOOL_COUNT] = {"Brush (B)",   "Erase (E)", "Select (S)",
                                            "Inspect (I)", "Spawn (P)", "Tile flags (F)"};
const char* const kLayerNames[] = {"ground", "border", "bottom", "common", "top"};
constexpr int LAYER_COUNT = 5;
const char* const kTransitionNames[] = {"none", "stairs", "ladder", "teleport", "floorchange"};
constexpr int TRANSITION_COUNT = 5;
constexpr float PALETTE_CELL = 44.f;

// Draws an item sprite through the raw ImGui API (UV-based); works across imgui-sfml versions.
void itemImage(const SpriteAtlas& atlas, const ItemType& t, float size)
{
	const sf::Texture* tex = atlas.sheet(t.sprite.sheet);
	if (!tex) {
		ImGui::Dummy(ImVec2(size, size));
		return;
	}
	const sf::IntRect r = atlas.spriteRect(t);
	const sf::Vector2f ts(tex->getSize());
	ImGui::Image(ImTextureID(tex->getNativeHandle()), ImVec2(size, size),
	             ImVec2(r.position.x / ts.x, r.position.y / ts.y),
	             ImVec2((r.position.x + r.size.x) / ts.x, (r.position.y + r.size.y) / ts.y));
}

// Text input bound to a std::string; returns true when edited.
template <size_t N>
bool inputString(const char* label, std::string& value)
{
	char buf[N];
	std::snprintf(buf, sizeof(buf), "%s", value.c_str());
	if (!ImGui::InputText(label, buf, sizeof(buf))) {
		return false;
	}
	value = buf;
	return true;
}

std::string stackLabel(size_t index, const Item& it, const ItemType* ty)
{
	return std::format("{}. [{}] {} #{}{}{}{}", index, ty ? itemKindName(ty->kind) : "?", ty ? ty->name : "?",
	                   it.typeId, ty && ty->blocking ? " (block)" : "", it.transition ? " ->" : "",
	                   it.actionId ? " (A)" : "");
}

} // namespace

void EditorApp::drawUi()
{
	uiMenu();
	uiToolbar();
	uiPalette();
	uiItemTypeEditor();
	uiTileInspector();
	uiPopups();
	uiStatus();
}

// ------------------------------------------------------------------ menu

void EditorApp::uiMenu()
{
	if (!ImGui::BeginMainMenuBar()) {
		return;
	}
	uiFileMenu();
	uiEditMenu();
	uiViewMenu();
	uiMapMenu();
	ImGui::EndMainMenuBar();
}

void EditorApp::uiFileMenu()
{
	if (!ImGui::BeginMenu("File")) {
		return;
	}
	if (ImGui::MenuItem("New...")) {
		m_openNewPopup = true;
	}
	if (ImGui::MenuItem("Open...")) {
		m_openOpenPopup = true;
	}
	if (ImGui::MenuItem("Save", "Ctrl+S")) {
		saveMap(false);
	}
	if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) {
		saveMap(true);
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Quit")) {
		m_window.close();
	}
	ImGui::EndMenu();
}

void EditorApp::uiEditMenu()
{
	if (!ImGui::BeginMenu("Edit")) {
		return;
	}
	if (ImGui::MenuItem(("Undo " + m_document.undoLabel()).c_str(), "Ctrl+Z", false, m_document.canUndo())) {
		m_document.undo();
	}
	if (ImGui::MenuItem("Redo", "Ctrl+Y", false, m_document.canRedo())) {
		m_document.redo();
	}
	const TileRange s = selectionRange();
	if (ImGui::MenuItem("Copy", "Ctrl+C", false, m_hasSelection)) {
		m_document.copy(s.x0, s.y0, s.x1, s.y1, m_floor);
	}
	if (ImGui::MenuItem("Cut", "Ctrl+X", false, m_hasSelection)) {
		m_document.cut(s.x0, s.y0, s.x1, s.y1, m_floor);
	}
	ImGui::MenuItem("Paste at cursor", "Ctrl+V", false, false);
	if (ImGui::MenuItem("Delete selection", "Del", false, m_hasSelection)) {
		m_document.erase(s.x0, s.y0, s.x1, s.y1, m_floor);
	}
	ImGui::EndMenu();
}

void EditorApp::uiViewMenu()
{
	if (!ImGui::BeginMenu("View")) {
		return;
	}
	ImGui::MenuItem("Grid", "G", &m_showGrid);
	ImGui::MenuItem("Collision / PZ", nullptr, &m_showCollision);
	ImGui::MenuItem("Transitions", nullptr, &m_showTransitions);
	ImGui::MenuItem("Lower floor (z+1)", nullptr, &m_showLower);
	ImGui::MenuItem("Upper floor (z-1)", nullptr, &m_showUpper);
	ImGui::MenuItem("Stack depth", nullptr, &m_showOrder);
	ImGui::EndMenu();
}

void EditorApp::uiMapMenu()
{
	if (!ImGui::BeginMenu("Map")) {
		return;
	}
	if (ImGui::MenuItem("Properties...")) {
		requestPropertiesPopup();
	}
	if (ImGui::MenuItem("Toggle permanent chunk", "K", false, mouseTile().has_value())) {
		togglePermanentChunkAtCursor();
	}
	if (ImGui::MenuItem("Validate")) {
		m_validation = m_document.validate();
		setMessage(m_validation.empty() ? "Map is valid" : std::to_string(m_validation.size()) + " problem(s)");
	}
	if (ImGui::MenuItem("Import tileset...")) {
		m_openImportPopup = true;
	}
	ImGui::EndMenu();
}

// Copies the current map properties into the popup buffers.
void EditorApp::requestPropertiesPopup()
{
	m_openPropsPopup = true;
	std::snprintf(m_newMapId, sizeof(m_newMapId), "%s", m_document.map.id.c_str());
	std::snprintf(m_newMapName, sizeof(m_newMapName), "%s", m_document.map.name.c_str());
}

// ------------------------------------------------------------------ toolbar

void EditorApp::uiToolbar()
{
	ImGui::SetNextWindowPos(ImVec2(300, 30), ImGuiCond_FirstUseEver);
	ImGui::Begin("Tools", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
	uiToolButtons();
	ImGui::SetNextItemWidth(120);
	ImGui::SliderInt("Brush size", &m_brushSize, 1, 9);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(100);
	if (ImGui::InputInt("Floor (PgUp/PgDn)", &m_floor)) {
		m_floor = std::clamp(m_floor, 0, MAX_Z);
	}
	if (m_tool == Tool::Flags) {
		uiFlagBrush();
	}
	uiViewToggles();
	ImGui::End();
}

void EditorApp::uiToolButtons()
{
	for (int i = 0; i < TOOL_COUNT; ++i) {
		if (i > 0) {
			ImGui::SameLine();
		}
		if (ImGui::RadioButton(kToolNames[i], m_tool == Tool(i))) {
			m_tool = Tool(i);
		}
	}
}

void EditorApp::uiFlagBrush()
{
	int f = m_flagBrush;
	ImGui::RadioButton("Protection zone", &f, TILE_PROTECTION_ZONE);
	ImGui::SameLine();
	ImGui::RadioButton("No logout", &f, TILE_NO_LOGOUT);
	ImGui::SameLine();
	ImGui::RadioButton("Invisible wall", &f, TILE_BLOCK_PATH);
	m_flagBrush = uint8_t(f);
	ImGui::TextDisabled("Left: set flag, right: clear flag");
}

void EditorApp::uiViewToggles()
{
	ImGui::Checkbox("Collision", &m_showCollision);
	ImGui::SameLine();
	ImGui::Checkbox("Transitions", &m_showTransitions);
	ImGui::SameLine();
	ImGui::Checkbox("Lower floor", &m_showLower);
	ImGui::SameLine();
	ImGui::Checkbox("Upper floor", &m_showUpper);
	ImGui::SameLine();
	ImGui::Checkbox("Stack depth", &m_showOrder);
}

// ------------------------------------------------------------------ palette

void EditorApp::uiPalette()
{
	ImGui::SetNextWindowPos(ImVec2(0, 30), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(290, 470), ImGuiCond_FirstUseEver);
	ImGui::Begin("Palette");
	const char* kinds[] = {"all", "ground", "border", "bottom", "common", "top"};
	int k = m_paletteKind + 1;
	ImGui::SetNextItemWidth(100);
	if (ImGui::Combo("Kind", &k, kinds, LAYER_COUNT + 1)) {
		m_paletteKind = k - 1;
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(100);
	ImGui::InputText("Search", m_search, sizeof(m_search));
	ImGui::BeginChild("items");
	const int perRow = std::max(1, int(ImGui::GetContentRegionAvail().x / PALETTE_CELL));
	int shown = 0;
	for (const ItemType* t : m_types.all()) {
		if (paletteMatches(*t)) {
			uiPaletteItem(*t, shown++, perRow);
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

bool EditorApp::paletteMatches(const ItemType& t) const
{
	if (m_paletteKind >= 0 && int(t.kind) != m_paletteKind) {
		return false;
	}
	return m_search[0] == '\0' || t.name.find(m_search) != std::string::npos;
}

void EditorApp::uiPaletteItem(const ItemType& t, int index, int perRow)
{
	if (index % perRow != 0) {
		ImGui::SameLine();
	}
	const sf::Color frame = t.id == m_brushItem ? sf::Color(255, 200, 0) : sf::Color(50, 50, 60);
	if (ImGui::ImageButton(("##it" + std::to_string(t.id)).c_str(), itemSprite(t), {32, 32}, frame)) {
		m_brushItem = t.id;
		m_tool = Tool::Brush;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("#%d %s [%s]%s", t.id, t.name.c_str(), itemKindName(t.kind), t.blocking ? " blocking" : "");
	}
}

// ------------------------------------------------------------------ item type editor

void EditorApp::uiItemTypeEditor()
{
	ImGui::SetNextWindowPos(ImVec2(0, 505), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(290, 360), ImGuiCond_FirstUseEver);
	ImGui::Begin("Item type");
	if (ItemType* t = m_types.getMutable(m_brushItem)) {
		uiItemTypeFields(*t);
	}
	uiItemTypeButtons();
	ImGui::End();
}

void EditorApp::uiItemTypeFields(ItemType& t)
{
	itemImage(m_atlas, t, 48);
	ImGui::SameLine();
	ImGui::Text("ID %d", t.id);
	inputString<64>("Name", t.name);
	int kind = int(t.kind);
	if (ImGui::Combo("Layer", &kind, kLayerNames, LAYER_COUNT)) {
		t.kind = ItemKind(kind);
	}
	uiSheetCombo(t);
	if (ImGui::InputInt("Sprite", &t.sprite.index)) {
		t.sprite.index = std::clamp(t.sprite.index, 0, std::max(0, m_atlas.cellCount(t.sprite.sheet) - 1));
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

void EditorApp::uiSheetCombo(ItemType& t)
{
	std::vector<const char*> names;
	int current = 0;
	for (const auto& [name, path] : m_types.sheets) {
		if (name == t.sprite.sheet) {
			current = int(names.size());
		}
		names.push_back(name.c_str());
	}
	if (!names.empty() && ImGui::Combo("Sheet", &current, names.data(), int(names.size()))) {
		t.sprite.sheet = names[current];
	}
}

void EditorApp::uiItemTypeButtons()
{
	if (ImGui::Button("New type")) {
		ItemType nt;
		nt.id = m_types.nextFreeId();
		nt.name = "new item";
		nt.sprite.sheet = m_types.sheets.empty() ? "" : m_types.sheets.begin()->first;
		// same sub-file as the selected type, so related types stay together
		const ItemType* selected = m_types.get(m_brushItem);
		nt.file = selected && !selected->file.empty() ? selected->file : "items/new.json";
		m_types.add(nt);
		m_brushItem = nt.id;
	}
	ImGui::SameLine();
	if (ImGui::Button("Save items.json")) {
		const bool ok = m_types.save(m_root / "Data" / "items.json");
		setMessage(ok ? "items.json saved (restart server/client to apply)" : "items.json save failed");
	}
}

// ------------------------------------------------------------------ tile inspector

void EditorApp::uiTileInspector()
{
	ImGui::SetNextWindowPos(ImVec2(1230, 30), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(365, 600), ImGuiCond_FirstUseEver);
	ImGui::Begin("Tile inspector");
	if (m_selectedTile) {
		uiTileDetails(*m_selectedTile);
	} else {
		ImGui::TextWrapped(
		    "Use the Inspect tool (I) and click a tile to see its item stack, render order, collision and transitions.");
	}
	uiValidation();
	ImGui::End();
}

void EditorApp::uiTileDetails(const Position& p)
{
	ImGui::Text("Tile %d,%d,%d", p.x, p.y, p.z);
	const Tile* t = m_document.map.getTile(p);
	if (!t) {
		ImGui::TextDisabled("(empty)");
		if (ImGui::Button("Add brush item here")) {
			m_document.placeItem(p, Item(m_brushItem));
		}
		return;
	}
	ImGui::Text("Walkable: %s   Ground: %s", t->isWalkable(m_types) ? "yes" : "NO",
	            t->hasGround(m_types) ? "yes" : "no");
	uiTileFlags(p, *t);
	uiStackList(*t);
	uiStackButtons(p);
	uiItemProperties(p);
}

void EditorApp::uiTileFlags(const Position& p, const Tile& t)
{
	int flags = t.flags;
	bool changed = ImGui::CheckboxFlags("PZ", &flags, TILE_PROTECTION_ZONE);
	ImGui::SameLine();
	changed |= ImGui::CheckboxFlags("No logout", &flags, TILE_NO_LOGOUT);
	ImGui::SameLine();
	changed |= ImGui::CheckboxFlags("Invisible wall", &flags, TILE_BLOCK_PATH);
	if (changed) {
		m_document.setFlags(p, uint8_t(flags));
	}
}

void EditorApp::uiStackList(const Tile& t)
{
	ImGui::SeparatorText("Stack (render order: bottom -> top)");
	for (size_t i = 0; i < t.items().size(); ++i) {
		const Item& it = t.items()[i];
		const ItemType* ty = m_types.get(it.typeId);
		ImGui::PushID(int(i));
		if (ty) {
			itemImage(m_atlas, *ty, 20);
			ImGui::SameLine();
		}
		if (ImGui::Selectable(stackLabel(i, it, ty).c_str(), m_selectedItem == int(i))) {
			m_selectedItem = int(i);
		}
		ImGui::PopID();
	}
	if (m_selectedItem >= int(t.items().size())) {
		m_selectedItem = -1;
	}
}

void EditorApp::uiStackButtons(const Position& p)
{
	if (m_selectedItem >= 0) {
		if (ImGui::Button("Up") && m_document.shiftItem(p, m_selectedItem, 1)) {
			++m_selectedItem;
		}
		ImGui::SameLine();
		if (ImGui::Button("Down") && m_document.shiftItem(p, m_selectedItem, -1)) {
			--m_selectedItem;
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			m_document.removeItemAt(p, m_selectedItem);
			m_selectedItem = -1;
		}
	}
	if (ImGui::Button("Add brush item here")) {
		m_document.placeItem(p, Item(m_brushItem));
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear tile")) {
		m_document.clearTile(p);
		m_selectedItem = -1;
	}
}

// Edits a copy of the selected item and writes it back (one undo step) when anything changed.
void EditorApp::uiItemProperties(const Position& p)
{
	const Tile* t = m_document.map.getTile(p); // re-read: the stack buttons may have changed the tile
	if (!t || m_selectedItem < 0 || size_t(m_selectedItem) >= t->items().size()) {
		return;
	}
	ImGui::SeparatorText("Item properties");
	Item it = t->items()[m_selectedItem];
	bool modified = false;
	int count = it.count, actionId = it.actionId;
	if (ImGui::InputInt("Count", &count)) {
		it.count = uint16_t(std::clamp(count, 1, int(m_types.maxStackOf(it.typeId))));
		modified = true;
	}
	if (ImGui::InputInt("Action id (Lua)", &actionId)) {
		it.actionId = uint16_t(std::clamp(actionId, 0, 65535));
		modified = true;
	}
	modified |= uiTransitionEditor(p, it);
	modified |= uiCustomProperties(it);
	if (modified) {
		m_document.replaceItem(p, m_selectedItem, it);
	}
}

bool EditorApp::uiTransitionEditor(const Position& p, Item& it)
{
	bool modified = false;
	int type = it.transition ? int(it.transition->type) : 0;
	if (ImGui::Combo("Transition", &type, kTransitionNames, TRANSITION_COUNT)) {
		if (type == 0) {
			it.transition.reset();
		} else {
			if (!it.transition) {
				it.transition = Transition{TransitionType::None, p};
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

bool EditorApp::uiTransitionDestination(Transition& tr)
{
	bool modified = false;
	int d[3] = {tr.dest.x, tr.dest.y, tr.dest.z};
	if (ImGui::InputInt3("Destination", d)) {
		tr.dest = {uint16_t(std::clamp(d[0], 0, 65535)), uint16_t(std::clamp(d[1], 0, 65535)),
		           uint8_t(std::clamp(d[2], 0, MAX_Z))};
		modified = true;
	}
	if (ImGui::Button(m_pickingDest ? "Click a tile on the map..." : "Pick destination on map")) {
		m_pickingDest = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Go to dest")) {
		m_floor = tr.dest.z;
		centerOn(tr.dest);
	}
	return modified;
}

bool EditorApp::uiCustomProperties(Item& it)
{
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

void EditorApp::uiValidation()
{
	if (m_validation.empty()) {
		return;
	}
	ImGui::SeparatorText("Validation");
	for (const auto& v : m_validation) {
		ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", v.c_str());
	}
}

// ------------------------------------------------------------------ status bar

void EditorApp::uiStatus()
{
	const ImVec2 ds = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(0, ds.y - 28));
	ImGui::SetNextWindowSize(ImVec2(ds.x, 28));
	ImGui::Begin("##status", nullptr,
	             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
	const auto p = mouseTile();
	const std::string tile = p ? p->str() : "-";
	const char* message = m_messageTime.getElapsedTime().asSeconds() < 6 ? m_message.c_str() : "";
	std::string chunk = "-";
	if (p) {
		const ChunkKey key = Map::chunkKeyOf(*p);
		chunk = std::to_string(Map::chunkX(key)) + "," + std::to_string(Map::chunkY(key)) +
		        (m_document.map.isChunkPermanent(key) ? " permanent" : "");
	}
	ImGui::Text("%s%s | %s | floor %d | %s | zoom %.2f | tile %s | chunk %s | tiles %zu | %s",
	            m_document.map.name.c_str(), m_document.dirty ? " *" : "", m_document.map.id.c_str(), m_floor,
	            kToolNames[int(m_tool)], m_zoom, tile.c_str(), chunk.c_str(), m_document.map.tileCount(), message);
	ImGui::End();
}

} // namespace g2d
