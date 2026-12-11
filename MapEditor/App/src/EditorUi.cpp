// ImGui panels: menu, toolbar, palette, item type editor, tile inspector and status bar.
#include "EditorApp.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <imgui-SFML.h>
#include <imgui.h>

namespace g2d {

namespace {

constexpr int TOOL_COUNT = 7;
const char* const kToolNames[TOOL_COUNT] = {"Brush (B)", "Erase (E)",      "Select (S)",  "Inspect (I)",
                                            "Spawn (P)", "Tile flags (F)", "Monsters (M)"};
const char* const kLayerNames[] = {"ground", "border", "bottom", "common", "top"};
constexpr int LAYER_COUNT = 5;
const char* const kTransitionNames[] = {"none", "stairs", "ladder", "teleport", "floorchange"};
constexpr int TRANSITION_COUNT = 5;
constexpr float PALETTE_CELL = 44.f;

// Draws an item sprite through the raw ImGui API (UV-based); works across imgui-sfml versions.
void itemImage(const SpriteAtlas& atlas, const ItemType& itemType, float size)
{
	const sf::Texture* texture = atlas.sheet(itemType.sprite.sheet);
	if (!texture) {
		ImGui::Dummy(ImVec2(size, size));
		return;
	}
	const sf::IntRect rectangle = SpriteAtlas::frameRect(itemType.sprite);
	const sf::Vector2f textureSize(texture->getSize());
	ImGui::Image(ImTextureID(texture->getNativeHandle()), ImVec2(size, size),
	             ImVec2(rectangle.position.x / textureSize.x, rectangle.position.y / textureSize.y),
	             ImVec2((rectangle.position.x + rectangle.size.x) / textureSize.x,
	                    (rectangle.position.y + rectangle.size.y) / textureSize.y));
}

// Text input bound to a std::string; returns true when edited.
template <size_t N>
bool inputString(const char* label, std::string& value)
{
	char buffer[N];
	std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
	if (!ImGui::InputText(label, buffer, sizeof(buffer))) {
		return false;
	}
	value = buffer;
	return true;
}

std::string stackLabel(size_t index, const Item& item, const ItemType* itemType)
{
	return std::format("{}. [{}] {} #{}{}{}{}", index, itemType ? itemKindName(itemType->kind) : "?",
	                   itemType ? itemType->name : "?", item.typeId, itemType && itemType->blocking ? " (block)" : "",
	                   item.transition ? " ->" : "", item.actionId ? " (A)" : "");
}

} // namespace

void EditorApp::drawUi()
{
	uiMenu();
	uiToolbar();
	uiPalette();
	uiItemTypeEditor();
	uiTileInspector();
	uiSpawnPanel();
	uiPopups();
	m_assetCreator.draw(m_assets);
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
	uiAssetsMenu();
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
	if (ImGui::MenuItem("Save monster spawns", nullptr, false, m_spawnLoadError.empty())) {
		saveSpawns();
	}
	if (ImGui::MenuItem("Reload monster spawns")) {
		loadSpawns();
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
	const TileRange selection = selectionRange();
	if (ImGui::MenuItem("Copy", "Ctrl+C", false, m_hasSelection)) {
		m_document.copy(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
	}
	if (ImGui::MenuItem("Cut", "Ctrl+X", false, m_hasSelection)) {
		m_document.cut(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
	}
	ImGui::MenuItem("Paste at cursor", "Ctrl+V", false, false);
	if (ImGui::MenuItem("Delete selection", "Del", false, m_hasSelection)) {
		m_document.erase(selection.minX, selection.minY, selection.maxX, selection.maxY, m_floor);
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
	ImGui::MenuItem("Monster spawns", nullptr, &m_showMonsterSpawns);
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
	ImGui::EndMenu();
}

void EditorApp::uiAssetsMenu()
{
	if (!ImGui::BeginMenu("Assets")) {
		return;
	}
	if (ImGui::MenuItem("Asset Creator...", "Ctrl+Shift+A")) {
		openAssetCreator();
	}
	if (ImGui::MenuItem("Import tileset...")) {
		m_openImportPopup = true;
	}
	ImGui::Separator();
	if (ImGui::MenuItem("Save item types")) {
		saveItemTypes();
	}
	ImGui::EndMenu();
}

// Copies the current map properties into the popup buffers.
void EditorApp::requestPropertiesPopup()
{
	m_openPropertiesPopup = true;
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
	int flags = m_flagBrush;
	ImGui::RadioButton("Protection zone", &flags, TILE_PROTECTION_ZONE);
	ImGui::SameLine();
	ImGui::RadioButton("No logout", &flags, TILE_NO_LOGOUT);
	ImGui::SameLine();
	ImGui::RadioButton("Invisible wall", &flags, TILE_BLOCK_PATH);
	m_flagBrush = uint8_t(flags);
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
	ImGui::SameLine();
	ImGui::Checkbox("Monster spawns", &m_showMonsterSpawns);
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
	for (const ItemType* itemType : m_types.all()) {
		if (paletteMatches(*itemType)) {
			uiPaletteItem(*itemType, shown++, perRow);
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

bool EditorApp::paletteMatches(const ItemType& itemType) const
{
	if (m_paletteKind >= 0 && int(itemType.kind) != m_paletteKind) {
		return false;
	}
	return m_search[0] == '\0' || itemType.name.find(m_search) != std::string::npos;
}

void EditorApp::uiPaletteItem(const ItemType& itemType, int index, int perRow)
{
	if (index % perRow != 0) {
		ImGui::SameLine();
	}
	const sf::Color frame = itemType.id == m_brushItem ? sf::Color(255, 200, 0) : sf::Color(50, 50, 60);
	if (ImGui::ImageButton(("##it" + std::to_string(itemType.id)).c_str(), itemSprite(itemType), {32, 32}, frame)) {
		m_brushItem = itemType.id;
		m_tool = Tool::Brush;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("#%d %s [%s]%s", itemType.id, itemType.name.c_str(), itemKindName(itemType.kind),
		                  itemType.blocking ? " blocking" : "");
	}
}

// ------------------------------------------------------------------ item type editor

void EditorApp::uiItemTypeEditor()
{
	ImGui::SetNextWindowPos(ImVec2(0, 505), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(290, 360), ImGuiCond_FirstUseEver);
	ImGui::Begin("Item type");
	if (ItemType* itemType = m_types.getMutable(m_brushItem)) {
		uiItemTypeFields(*itemType);
	}
	uiItemTypeButtons();
	ImGui::End();
}

void EditorApp::uiItemTypeFields(ItemType& itemType)
{
	itemImage(m_atlas, itemType, 48);
	ImGui::SameLine();
	ImGui::Text("ID %d", itemType.id);
	inputString<64>("Name", itemType.name);
	int kind = int(itemType.kind);
	if (ImGui::Combo("Layer", &kind, kLayerNames, LAYER_COUNT)) {
		itemType.kind = ItemKind(kind);
	}
	uiSheetCombo(itemType);
	uiSpriteFields(itemType.sprite);
	ImGui::Checkbox("Blocking (collision)", &itemType.blocking);
	ImGui::Checkbox("Movable", &itemType.movable);
	if (ImGui::Checkbox("Stackable", &itemType.stackable) && itemType.stackable) {
		itemType.decayTime = 0; // stackable items cannot decay
		itemType.decayTo = NO_ITEM;
	}
	ImGui::SliderInt("Elevation px", &itemType.elevation, 0, 24);
	if (!itemType.stackable) {
		int decayTime = int(itemType.decayTime), decayTo = itemType.decayTo;
		if (ImGui::InputInt("Decay ms (0 = none)", &decayTime, 1000)) {
			itemType.decayTime = uint32_t(std::max(0, decayTime));
		}
		if (itemType.decays() && ImGui::InputInt("Decay to (0 = remove)", &decayTo)) {
			itemType.decayTo = m_types.get(uint16_t(std::clamp(decayTo, 0, 0xFFFF))) ? uint16_t(decayTo) : NO_ITEM;
		}
	}
	ImGui::TextDisabled("File: Data/%s", itemType.file.empty() ? "items/new.json" : itemType.file.c_str());
}

// Size, frame rectangles and timing of a sprite. Frames added here continue the row to the right of the last one.
void EditorApp::uiSpriteFields(SpriteDefinition& sprite)
{
	bool edited = false;
	const int largest = MAX_SPRITE_TILES * m_atlas.tileSize;
	int size[2] = {sprite.width, sprite.height};
	if (ImGui::InputInt2("Size px", size)) {
		sprite.width = std::clamp(size[0], 1, largest);
		sprite.height = std::clamp(size[1], 1, largest);
	}
	int frameCount = sprite.frameCount();
	if (ImGui::InputInt("Frames", &frameCount)) {
		frameCount = std::clamp(frameCount, 1, 64);
		while (int(sprite.frames.size()) < frameCount) {
			const SpriteFrame last = sprite.frames.empty() ? SpriteFrame{} : sprite.frames.back();
			sprite.frames.push_back({last.x + sprite.width, last.y});
		}
		sprite.frames.resize(size_t(frameCount));
		edited = true;
	}
	m_spriteFrame = std::clamp(m_spriteFrame, 0, sprite.frameCount() - 1);
	if (sprite.frameCount() > 1) {
		ImGui::SliderInt("Edit frame", &m_spriteFrame, 0, sprite.frameCount() - 1);
	}
	SpriteFrame& frame = sprite.frames[size_t(m_spriteFrame)];
	int position[2] = {frame.x, frame.y};
	if (ImGui::InputInt2("Frame x, y", position)) {
		frame.x = std::max(0, position[0]);
		frame.y = std::max(0, position[1]);
	}
	if (sprite.isAnimated()) {
		if (ImGui::InputInt("Frame ms", &sprite.frameMilliseconds)) {
			sprite.frameMilliseconds = std::max(MIN_FRAME_MILLISECONDS, sprite.frameMilliseconds);
			edited = true;
		}
		edited |= ImGui::Checkbox("Synchronised", &sprite.isSynchronised);
	}
	if (edited) {
		spritesEdited();
	}
}

void EditorApp::spritesEdited()
{
	m_assets.rebuildAnimationGroups();
	m_animationTimers.reset(m_assets.animationGroups());
}

void EditorApp::uiSheetCombo(ItemType& itemType)
{
	std::vector<const char*> names;
	int current = 0;
	for (const auto& [name, path] : m_assets.sheets) {
		if (name == itemType.sprite.sheet) {
			current = int(names.size());
		}
		names.push_back(name.c_str());
	}
	if (!names.empty() && ImGui::Combo("Sheet", &current, names.data(), int(names.size()))) {
		itemType.sprite.sheet = names[current];
	}
}

void EditorApp::uiItemTypeButtons()
{
	if (ImGui::Button("New type")) {
		ItemType itemType;
		itemType.id = m_types.nextFreeId();
		itemType.name = "new item";
		itemType.sprite = m_assets.defaultSprite();
		itemType.sprite.sheet = m_assets.sheets.empty() ? "" : m_assets.sheets.begin()->first;
		// same sub-file as the selected type, so related types stay together
		const ItemType* selected = m_types.get(m_brushItem);
		itemType.file = selected && !selected->file.empty() ? selected->file : "items/new.json";
		m_types.add(itemType);
		m_brushItem = itemType.id;
	}
	ImGui::SameLine();
	if (ImGui::Button("Save assets")) {
		saveItemTypes();
	}
	ImGui::SameLine();
	if (ImGui::Button("Asset Creator")) {
		openAssetCreator();
	}
}

void EditorApp::saveItemTypes()
{
	std::string error;
	const bool ok = m_assets.saveItems(m_root / "Data" / "assets.json", error);
	setMessage(ok ? "Item types saved to their asset files (restart server/client to apply)"
	              : "Saving the assets failed: " + error);
}

// ------------------------------------------------------------------ tile inspector

void EditorApp::uiTileInspector()
{
	ImGui::SetNextWindowPos(ImVec2(1230, 30), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(365, 420), ImGuiCond_FirstUseEver);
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

void EditorApp::uiTileDetails(const Position& position)
{
	ImGui::Text("Tile %d,%d,%d", position.x, position.y, position.z);
	const Tile* tile = m_document.map.getTile(position);
	if (!tile) {
		ImGui::TextDisabled("(empty)");
		if (ImGui::Button("Add brush item here")) {
			m_document.placeItem(position, Item(m_brushItem));
		}
		return;
	}
	ImGui::Text("Walkable: %s   Ground: %s", tile->isWalkable(m_types) ? "yes" : "NO",
	            tile->hasGround(m_types) ? "yes" : "no");
	uiTileFlags(position, *tile);
	uiStackList(*tile);
	uiStackButtons(position);
	uiItemProperties(position);
}

void EditorApp::uiTileFlags(const Position& position, const Tile& tile)
{
	int flags = tile.flags;
	bool changed = ImGui::CheckboxFlags("PZ", &flags, TILE_PROTECTION_ZONE);
	ImGui::SameLine();
	changed |= ImGui::CheckboxFlags("No logout", &flags, TILE_NO_LOGOUT);
	ImGui::SameLine();
	changed |= ImGui::CheckboxFlags("Invisible wall", &flags, TILE_BLOCK_PATH);
	if (changed) {
		m_document.setFlags(position, uint8_t(flags));
	}
}

void EditorApp::uiStackList(const Tile& tile)
{
	ImGui::SeparatorText("Stack (render order: bottom -> top)");
	for (size_t i = 0; i < tile.items().size(); ++i) {
		const Item& item = tile.items()[i];
		const ItemType* itemType = m_types.get(item.typeId);
		ImGui::PushID(int(i));
		if (itemType) {
			itemImage(m_atlas, *itemType, 20);
			ImGui::SameLine();
		}
		if (ImGui::Selectable(stackLabel(i, item, itemType).c_str(), m_selectedItem == int(i))) {
			m_selectedItem = int(i);
		}
		ImGui::PopID();
	}
	if (m_selectedItem >= int(tile.items().size())) {
		m_selectedItem = -1;
	}
}

void EditorApp::uiStackButtons(const Position& position)
{
	if (m_selectedItem >= 0) {
		if (ImGui::Button("Up") && m_document.shiftItem(position, m_selectedItem, 1)) {
			++m_selectedItem;
		}
		ImGui::SameLine();
		if (ImGui::Button("Down") && m_document.shiftItem(position, m_selectedItem, -1)) {
			--m_selectedItem;
		}
		ImGui::SameLine();
		if (ImGui::Button("Delete")) {
			m_document.removeItemAt(position, m_selectedItem);
			m_selectedItem = -1;
		}
	}
	if (ImGui::Button("Add brush item here")) {
		m_document.placeItem(position, Item(m_brushItem));
	}
	ImGui::SameLine();
	if (ImGui::Button("Clear tile")) {
		m_document.clearTile(position);
		m_selectedItem = -1;
	}
}

// Edits a copy of the selected item and writes it back (one undo step) when anything changed.
void EditorApp::uiItemProperties(const Position& position)
{
	const Tile* tile = m_document.map.getTile(position); // re-read: the stack buttons may have changed the tile
	if (!tile || m_selectedItem < 0 || size_t(m_selectedItem) >= tile->items().size()) {
		return;
	}
	ImGui::SeparatorText("Item properties");
	Item item = tile->items()[m_selectedItem];
	bool modified = false;
	int count = item.count, actionId = item.actionId;
	if (ImGui::InputInt("Count", &count)) {
		item.count = uint16_t(std::clamp(count, 1, int(m_types.maxStackOf(item.typeId))));
		modified = true;
	}
	if (ImGui::InputInt("Action id (Lua)", &actionId)) {
		item.actionId = uint16_t(std::clamp(actionId, 0, 65535));
		modified = true;
	}
	modified |= uiTransitionEditor(position, item);
	modified |= uiCustomProperties(item);
	if (modified) {
		m_document.replaceItem(position, m_selectedItem, item);
	}
}

bool EditorApp::uiTransitionEditor(const Position& position, Item& item)
{
	bool modified = false;
	int type = item.transition ? int(item.transition->type) : 0;
	if (ImGui::Combo("Transition", &type, kTransitionNames, TRANSITION_COUNT)) {
		if (type == 0) {
			item.transition.reset();
		} else {
			if (!item.transition) {
				item.transition = Transition{TransitionType::None, position};
			}
			item.transition->type = TransitionType(type);
		}
		modified = true;
	}
	if (item.transition && item.transition->type == TransitionType::Ladder) {
		// computed from the ladder's position; nothing to edit
		const std::optional<Position> target = transitionTarget(*item.transition, position);
		ImGui::TextDisabled("Destination: %s (one floor up, south of the ladder)",
		                    target ? target->str().c_str() : "none on the top floor");
	} else if (item.transition) {
		modified |= uiTransitionDestination(*item.transition);
	}
	return modified;
}

bool EditorApp::uiTransitionDestination(Transition& transition)
{
	bool modified = false;
	int destination[3] = {transition.destination.x, transition.destination.y, transition.destination.z};
	if (ImGui::InputInt3("Destination", destination)) {
		transition.destination = {uint16_t(std::clamp(destination[0], 0, 65535)),
		                          uint16_t(std::clamp(destination[1], 0, 65535)),
		                          uint8_t(std::clamp(destination[2], 0, MAX_Z))};
		modified = true;
	}
	if (ImGui::Button(m_pickingDest ? "Click a tile on the map..." : "Pick destination on map")) {
		m_pickingDest = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Go to dest")) {
		m_floor = transition.destination.z;
		centerOn(transition.destination);
	}
	return modified;
}

bool EditorApp::uiCustomProperties(Item& item)
{
	ImGui::SeparatorText("Custom properties");
	bool modified = false;
	for (size_t i = 0; i < item.properties.size(); ++i) {
		ImGui::PushID(int(1000 + i));
		ImGui::SetNextItemWidth(90);
		modified |= inputString<64>("##k", item.properties[i].first);
		ImGui::SameLine();
		ImGui::SetNextItemWidth(150);
		modified |= inputString<128>("##v", item.properties[i].second);
		ImGui::SameLine();
		const bool remove = ImGui::SmallButton("x");
		ImGui::PopID();
		if (remove) {
			item.properties.erase(item.properties.begin() + std::ptrdiff_t(i));
			return true;
		}
	}
	if (ImGui::SmallButton("+ property")) {
		item.properties.emplace_back("key", "value");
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
	for (const auto& problem : m_validation) {
		ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", problem.c_str());
	}
}

// ------------------------------------------------------------------ status bar

void EditorApp::uiStatus()
{
	const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(0, displaySize.y - 28));
	ImGui::SetNextWindowSize(ImVec2(displaySize.x, 28));
	ImGui::Begin("##status", nullptr,
	             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
	const auto tilePosition = mouseTile();
	const std::string tile = tilePosition ? tilePosition->str() : "-";
	const char* message = m_messageTime.getElapsedTime().asSeconds() < 6 ? m_message.c_str() : "";
	std::string chunk = "-";
	if (tilePosition) {
		const ChunkKey key = Map::chunkKeyOf(*tilePosition);
		chunk = std::to_string(Map::chunkX(key)) + "," + std::to_string(Map::chunkY(key)) +
		        (m_document.map.isChunkPermanent(key) ? " permanent" : "");
	}
	ImGui::Text("%s%s%s | %s | floor %d | %s | zoom %.2f | tile %s | chunk %s | tiles %zu | %s",
	            m_document.map.name.c_str(), m_document.dirty ? " *" : "", m_spawnFile.dirty ? " | spawns *" : "",
	            m_document.map.id.c_str(), m_floor, kToolNames[int(m_tool)], m_zoom, tile.c_str(), chunk.c_str(),
	            m_document.map.tileCount(), message);
	ImGui::End();
}

} // namespace g2d
