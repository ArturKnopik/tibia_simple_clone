// Monster spawns (Lua/world/spawns.lua): the Monsters tool and the Spawns panel.
#include "EditorApp.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <imgui.h>

namespace g2d {

namespace {

std::string spawnLabel(const MonsterSpawn& spawn)
{
	std::string monsters;
	for (const MonsterSpawn::Monster& monster : spawn.monsters) {
		monsters += std::format("{}{} x{}", monsters.empty() ? "" : ", ", monster.name, monster.count);
	}
	return std::format("{} r{} {}s: {}", spawn.center.str(), spawn.radius, spawn.respawnSeconds,
	                   monsters.empty() ? "(no monsters)" : monsters);
}

std::string commentText(const MonsterSpawn& spawn)
{
	std::string text;
	for (const std::string& line : spawn.comment) {
		text += line + "\n";
	}
	return text;
}

} // namespace

std::filesystem::path EditorApp::spawnFilePath() const { return m_root / "Lua" / "world" / "spawns.lua"; }

void EditorApp::loadSpawns()
{
	m_selectedSpawn.reset();
	m_pickingSpawnCenter = false;
	m_spawnFile = SpawnFile();
	m_spawnFile.monsterNames = findMonsterNames(m_root / "Lua" / "monsters");
	std::string error;
	if (!m_spawnFile.load(spawnFilePath(), error)) {
		// keep nothing: saving an empty list over a file we could not read would lose its spawns
		m_spawnFile.spawns.clear();
		m_spawnLoadError = error;
		setMessage("Monster spawns not loaded: " + error);
		return;
	}
	m_spawnLoadError.clear();
}

void EditorApp::saveSpawns()
{
	if (!m_spawnLoadError.empty()) {
		setMessage("Monster spawns were not loaded; fix the file and reload it first");
		return;
	}
	std::string error;
	if (m_spawnFile.save(spawnFilePath(), error)) {
		setMessage("Saved " + spawnFilePath().string() + " (reload scripts on the server to apply)");
	} else {
		setMessage("Spawns not saved: " + error);
	}
}

// Left click selects the spawn under the cursor; outside every spawn it remembers the tile for "New spawn".
void EditorApp::applyMonsterSpawnTool(const Position& position)
{
	if (const std::optional<size_t> spawnIndex = m_spawnFile.spawnAt(position)) {
		selectSpawn(spawnIndex, false);
		m_spawnClickTile.reset();
		return;
	}
	selectSpawn(std::nullopt, false);
	m_spawnClickTile = position;
}

void EditorApp::selectSpawn(std::optional<size_t> spawnIndex, bool focus)
{
	if (m_selectedSpawn != spawnIndex) {
		m_pickingSpawnCenter = false;
	}
	m_selectedSpawn = spawnIndex;
	if (focus && spawnIndex && *spawnIndex < m_spawnFile.spawns.size()) {
		const Position center = m_spawnFile.spawns[*spawnIndex].center;
		m_floor = center.z;
		centerOn(center);
	}
}

// ------------------------------------------------------------------ panel

void EditorApp::uiSpawnPanel()
{
	ImGui::SetNextWindowPos(ImVec2(1230, 455), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(365, 410), ImGuiCond_FirstUseEver);
	ImGui::Begin("Monster spawns");
	uiSpawnFileButtons();
	if (!m_spawnLoadError.empty()) {
		ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "Not loaded: %s", m_spawnLoadError.c_str());
		ImGui::End();
		return;
	}
	if (m_selectedSpawn && *m_selectedSpawn >= m_spawnFile.spawns.size()) {
		m_selectedSpawn.reset();
	}
	uiSpawnList();
	if (m_selectedSpawn) {
		uiSpawnDetails(*m_selectedSpawn);
	} else {
		uiNewSpawn();
	}
	ImGui::End();
}

void EditorApp::uiSpawnFileButtons()
{
	ImGui::TextDisabled("Lua/world/spawns.lua%s", m_spawnFile.dirty ? " (modified)" : "");
	ImGui::BeginDisabled(!m_spawnLoadError.empty());
	if (ImGui::Button("Save spawns")) {
		saveSpawns();
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	if (ImGui::Button("Reload")) {
		loadSpawns();
	}
	ImGui::SameLine();
	ImGui::TextDisabled("Monsters tool (M)");
}

void EditorApp::uiSpawnList()
{
	ImGui::SeparatorText(std::format("Spawns ({})", m_spawnFile.spawns.size()).c_str());
	ImGui::BeginChild("spawnList", ImVec2(0, 90), ImGuiChildFlags_Borders);
	for (size_t i = 0; i < m_spawnFile.spawns.size(); ++i) {
		ImGui::PushID(int(i));
		if (ImGui::Selectable(spawnLabel(m_spawnFile.spawns[i]).c_str(), m_selectedSpawn == i)) {
			selectSpawn(i, true);
			m_tool = Tool::Monsters;
		}
		ImGui::PopID();
	}
	ImGui::EndChild();
}

void EditorApp::uiSpawnDetails(size_t spawnIndex)
{
	const MonsterSpawn& spawn = m_spawnFile.spawns[spawnIndex];
	ImGui::SeparatorText(std::format("Spawn {}: monsters", spawn.center.str()).c_str());
	uiSpawnMonsters(spawnIndex);
	uiAddMonster(spawnIndex);
	ImGui::SeparatorText("Area");
	int center[3] = {spawn.center.x, spawn.center.y, spawn.center.z};
	if (ImGui::InputInt3("Center", center)) {
		m_spawnFile.setCenter(
		    spawnIndex, {uint16_t(std::clamp(center[0], 0, MAX_COORDINATE)),
		                 uint16_t(std::clamp(center[1], 0, MAX_COORDINATE)), uint8_t(std::clamp(center[2], 0, MAX_Z))});
	}
	if (ImGui::Button(m_pickingSpawnCenter ? "Click a tile on the map..." : "Pick center on map")) {
		m_pickingSpawnCenter = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("Go to")) {
		selectSpawn(spawnIndex, true);
	}
	int radius = spawn.radius, respawn = spawn.respawnSeconds;
	ImGui::SetNextItemWidth(120);
	if (ImGui::InputInt("Radius (tiles)", &radius)) {
		m_spawnFile.setRadius(spawnIndex, radius);
	}
	ImGui::SetNextItemWidth(120);
	if (ImGui::InputInt("Respawn (seconds)", &respawn)) {
		m_spawnFile.setRespawn(spawnIndex, respawn);
	}
	char comment[512];
	std::snprintf(comment, sizeof(comment), "%s", commentText(spawn).c_str());
	if (ImGui::InputTextMultiline("Comment", comment, sizeof(comment), ImVec2(0, ImGui::GetTextLineHeight() * 3))) {
		m_spawnFile.setComment(spawnIndex, comment);
	}
	ImGui::Separator();
	if (ImGui::Button("Delete spawn")) {
		m_spawnFile.removeSpawn(spawnIndex);
		selectSpawn(std::nullopt, false);
		setMessage("Spawn deleted (save the spawns to keep it)");
	}
	ImGui::SameLine();
	if (ImGui::Button("Deselect")) {
		selectSpawn(std::nullopt, false);
	}
}

void EditorApp::uiSpawnMonsters(size_t spawnIndex)
{
	const auto& monsters = m_spawnFile.spawns[spawnIndex].monsters;
	if (monsters.empty()) {
		ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "No monsters: the server refuses such a spawn");
	}
	for (size_t i = 0; i < monsters.size(); ++i) {
		ImGui::PushID(int(i));
		const bool known = m_spawnFile.monsterNames.empty() ||
		                   std::find(m_spawnFile.monsterNames.begin(), m_spawnFile.monsterNames.end(),
		                             monsters[i].name) != m_spawnFile.monsterNames.end();
		int count = monsters[i].count;
		ImGui::SetNextItemWidth(90);
		if (ImGui::InputInt("##count", &count)) {
			m_spawnFile.setMonsterCount(spawnIndex, i, count);
		}
		ImGui::SameLine();
		if (known) {
			ImGui::TextUnformatted(monsters[i].name.c_str());
		} else {
			ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s (unknown type)", monsters[i].name.c_str());
		}
		ImGui::SameLine();
		const bool remove = ImGui::SmallButton("x");
		ImGui::PopID();
		if (remove) {
			m_spawnFile.removeMonster(spawnIndex, i);
			return;
		}
	}
}

void EditorApp::uiAddMonster(size_t spawnIndex)
{
	const std::vector<std::string>& names = m_spawnFile.monsterNames;
	if (names.empty()) {
		ImGui::TextDisabled("No monster types found in Lua/monsters");
		return;
	}
	m_newMonsterIndex = std::clamp(m_newMonsterIndex, 0, int(names.size()) - 1);
	ImGui::SetNextItemWidth(140);
	if (ImGui::BeginCombo("##monsterType", names[m_newMonsterIndex].c_str())) {
		for (int i = 0; i < int(names.size()); ++i) {
			if (ImGui::Selectable(names[i].c_str(), i == m_newMonsterIndex)) {
				m_newMonsterIndex = i;
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(80);
	if (ImGui::InputInt("##newCount", &m_newMonsterCount)) {
		m_newMonsterCount = std::clamp(m_newMonsterCount, 1, SpawnFile::MAX_MONSTER_COUNT);
	}
	ImGui::SameLine();
	if (ImGui::Button("Add monster")) {
		if (!m_spawnFile.addMonster(spawnIndex, names[m_newMonsterIndex], m_newMonsterCount)) {
			setMessage(names[m_newMonsterIndex] + " is already in this spawn: change its count");
		}
	}
}

void EditorApp::uiNewSpawn()
{
	ImGui::SeparatorText("New spawn");
	if (!m_spawnClickTile) {
		ImGui::TextWrapped("With the Monsters tool (M), click a tile outside the spawns to place a new spawn there.");
		return;
	}
	ImGui::SetNextItemWidth(120);
	if (ImGui::InputInt("Radius##new", &m_newSpawnRadius)) {
		m_newSpawnRadius = std::clamp(m_newSpawnRadius, 0, SpawnFile::MAX_RADIUS);
	}
	ImGui::SetNextItemWidth(120);
	if (ImGui::InputInt("Respawn s##new", &m_newSpawnRespawn)) {
		m_newSpawnRespawn =
		    std::clamp(m_newSpawnRespawn, SpawnFile::MIN_RESPAWN_SECONDS, SpawnFile::MAX_RESPAWN_SECONDS);
	}
	if (ImGui::Button(std::format("Create spawn at {}", m_spawnClickTile->str()).c_str())) {
		const size_t spawnIndex = m_spawnFile.addSpawn(*m_spawnClickTile, m_newSpawnRadius, m_newSpawnRespawn);
		if (!m_spawnFile.monsterNames.empty()) {
			m_newMonsterIndex = std::clamp(m_newMonsterIndex, 0, int(m_spawnFile.monsterNames.size()) - 1);
			m_spawnFile.addMonster(spawnIndex, m_spawnFile.monsterNames[m_newMonsterIndex], m_newMonsterCount);
		}
		selectSpawn(spawnIndex, false);
		m_spawnClickTile.reset();
	}
}

} // namespace g2d
