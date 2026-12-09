#include "EditorDocument.h"

#include "Protocol/Protocol.h"
#include "Serialization/MapIO.h"

#include <algorithm>

namespace g2d {

void EditorDocument::newMap(const std::string& id, const std::string& name, uint16_t fillWidth, uint16_t fillHeight,
                            uint16_t fillGround, uint8_t z)
{
	map.clear();
	map.id = id;
	map.name = name;
	map.spawn = {uint16_t(fillWidth / 2), uint16_t(fillHeight / 2), z};
	map.metadata = nlohmann::json::object();
	map.tilesets.clear();
	for (auto& [k, v] : m_types.sheets) {
		map.tilesets.push_back(k);
	}
	if (fillGround && m_types.get(fillGround)) {
		for (uint16_t x = 0; x < fillWidth; ++x) {
			for (uint16_t y = 0; y < fillHeight; ++y) {
				map.getOrCreateTile({x, y, z}).addItem(Item(fillGround), m_types);
			}
		}
	}
	m_undo.clear();
	m_redo.clear();
	path.clear();
	dirty = true;
}

bool EditorDocument::load(const std::filesystem::path& file, std::string& error)
{
	Map m;
	if (!loadMap(file, m, m_types, error)) {
		return false;
	}
	m.loadAllChunks(); // the editor works on the whole world in memory
	map.clear();
	map.id = m.id;
	map.name = m.name;
	for (ChunkKey chunk : m.permanentChunks()) {
		map.setChunkPermanent(chunk, true);
	}
	map.spawn = m.spawn;
	map.tilesets = m.tilesets;
	map.metadata = m.metadata;
	m.forEachTile([&](const Tile& t) {
		Tile& nt = map.getOrCreateTile(t.position());
		nt.flags = t.flags;
		nt.itemsMutable() = t.items();
	});
	path = file;
	m_undo.clear();
	m_redo.clear();
	dirty = false;
	return true;
}

bool EditorDocument::save(const std::filesystem::path& file, std::string& error)
{
	if (!saveMap(file, map, error)) {
		return false;
	}
	path = file;
	dirty = false;
	return true;
}

EditorDocument::TileState EditorDocument::capture(const Position& p) const
{
	TileState s;
	if (const Tile* t = map.getTile(p)) {
		s.exists = true;
		s.items = t->items();
		s.flags = t->flags;
	}
	return s;
}

void EditorDocument::apply(const Position& p, const TileState& s)
{
	if (!s.exists) {
		map.removeTile(p);
		return;
	}
	Tile& t = map.getOrCreateTile(p);
	t.itemsMutable() = s.items;
	t.flags = s.flags;
}

void EditorDocument::begin(const std::string& label)
{
	if (m_depth++ == 0) {
		m_current = Op{label, {}};
		m_touched.clear();
	}
}

void EditorDocument::end()
{
	if (m_depth == 0 || --m_depth > 0) {
		return;
	}
	Op op = std::move(*m_current);
	m_current.reset();
	for (auto& c : op.changes) {
		c.after = capture(c.pos);
	}
	std::erase_if(op.changes, [](const Change& c) { return c.before == c.after; });
	if (op.changes.empty()) {
		return;
	}
	m_undo.push_back(std::move(op));
	if (m_undo.size() > MAX_UNDO) {
		m_undo.erase(m_undo.begin());
	}
	m_redo.clear();
	dirty = true;
}

void EditorDocument::autoBegin()
{
	m_autoOp = m_depth == 0;
	if (m_autoOp) {
		begin("edit");
	}
}
void EditorDocument::autoEnd()
{
	if (m_autoOp) {
		m_autoOp = false;
		end();
	}
}

Tile* EditorDocument::touch(const Position& p, bool create)
{
	if (!Map::isValidPosition(p)) {
		return nullptr;
	}
	if (m_current && !m_touched.count(p)) {
		m_touched[p] = m_current->changes.size();
		m_current->changes.push_back({p, capture(p), {}});
	}
	return create ? &map.getOrCreateTile(p) : map.getTile(p);
}

bool EditorDocument::placeItem(const Position& p, const Item& item)
{
	const ItemType* type = m_types.get(item.typeId);
	if (!type || !Map::isValidPosition(p)) {
		return false;
	}
	if (const Tile* t = map.getTile(p)) {
		if (t->items().size() >= MAX_ITEMS_PER_TILE) {
			return false;
		}
		for (auto& it : t->items()) { // do not stack the same item twice in one layer while dragging
			const ItemType* ot = m_types.get(it.typeId);
			if (it.typeId == item.typeId && ot && ot->kind == type->kind) {
				return false;
			}
		}
	}
	autoBegin();
	touch(p, true)->addItem(item, m_types);
	autoEnd();
	return true;
}

bool EditorDocument::removeTopItem(const Position& p)
{
	const Tile* t = map.getTile(p);
	if (!t || t->items().empty()) {
		return false;
	}
	return removeItemAt(p, t->items().size() - 1);
}

bool EditorDocument::removeItemAt(const Position& p, size_t index)
{
	const Tile* t = map.getTile(p);
	if (!t || index >= t->items().size()) {
		return false;
	}
	autoBegin();
	Tile* tt = touch(p, false);
	tt->removeItem(index);
	if (tt->items().empty() && tt->flags == 0) {
		map.removeTile(p);
	}
	autoEnd();
	return true;
}

bool EditorDocument::shiftItem(const Position& p, size_t index, int delta)
{
	Tile* t = map.getTile(p);
	if (!t) {
		return false;
	}
	Tile copy = *t;
	if (!copy.shiftItem(index, delta, m_types)) {
		return false;
	}
	autoBegin();
	touch(p, false)->shiftItem(index, delta, m_types);
	autoEnd();
	return true;
}

bool EditorDocument::replaceItem(const Position& p, size_t index, const Item& item)
{
	const Tile* t = map.getTile(p);
	if (!t || index >= t->items().size() || t->items()[index].typeId != item.typeId) {
		return false;
	}
	if (t->items()[index] == item) {
		return false;
	}
	autoBegin();
	touch(p, false)->itemsMutable()[index] = item;
	autoEnd();
	return true;
}

bool EditorDocument::setFlags(const Position& p, uint8_t flags)
{
	if (!Map::isValidPosition(p)) {
		return false;
	}
	const Tile* t = map.getTile(p);
	if ((t ? t->flags : 0) == flags) {
		return false;
	}
	autoBegin();
	touch(p, true)->flags = flags;
	autoEnd();
	return true;
}

bool EditorDocument::clearTile(const Position& p)
{
	if (!map.getTile(p)) {
		return false;
	}
	autoBegin();
	touch(p, false);
	map.removeTile(p);
	autoEnd();
	return true;
}

void EditorDocument::setChunkPermanent(ChunkKey chunk, bool permanent)
{
	if (map.isChunkPermanent(chunk) != permanent) {
		map.setChunkPermanent(chunk, permanent);
		dirty = true;
	}
}

bool EditorDocument::undo()
{
	if (m_undo.empty() || m_depth) {
		return false;
	}
	Op op = std::move(m_undo.back());
	m_undo.pop_back();
	for (auto it = op.changes.rbegin(); it != op.changes.rend(); ++it) {
		apply(it->pos, it->before);
	}
	m_redo.push_back(std::move(op));
	dirty = true;
	return true;
}

bool EditorDocument::redo()
{
	if (m_redo.empty() || m_depth) {
		return false;
	}
	Op op = std::move(m_redo.back());
	m_redo.pop_back();
	for (auto& c : op.changes) {
		apply(c.pos, c.after);
	}
	m_undo.push_back(std::move(op));
	dirty = true;
	return true;
}

void EditorDocument::copy(int x0, int y0, int x1, int y1, int z)
{
	m_clipboard.clear();
	if (x0 > x1) {
		std::swap(x0, x1);
	}
	if (y0 > y1) {
		std::swap(y0, y1);
	}
	for (int x = std::max(0, x0); x <= x1; ++x) {
		for (int y = std::max(0, y0); y <= y1; ++y) {
			if (const Tile* t = map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)})) {
				m_clipboard.push_back({x - x0, y - y0, t->items(), t->flags});
			}
		}
	}
}

void EditorDocument::erase(int x0, int y0, int x1, int y1, int z)
{
	if (x0 > x1) {
		std::swap(x0, x1);
	}
	if (y0 > y1) {
		std::swap(y0, y1);
	}
	begin("delete");
	for (int x = std::max(0, x0); x <= x1; ++x) {
		for (int y = std::max(0, y0); y <= y1; ++y) {
			clearTile({uint16_t(x), uint16_t(y), uint8_t(z)});
		}
	}
	end();
}

void EditorDocument::cut(int x0, int y0, int x1, int y1, int z)
{
	copy(x0, y0, x1, y1, z);
	erase(x0, y0, x1, y1, z);
}

void EditorDocument::paste(const Position& at)
{
	if (m_clipboard.empty()) {
		return;
	}
	begin("paste");
	for (auto& c : m_clipboard) {
		const int x = at.x + c.dx, y = at.y + c.dy;
		if (x > 0xFFFF || y > 0xFFFF) {
			continue;
		}
		const Position p{uint16_t(x), uint16_t(y), at.z};
		if (!Map::isValidPosition(p)) {
			continue;
		}
		Tile* t = touch(p, true);
		t->itemsMutable() = c.items;
		t->flags = c.flags;
	}
	end();
}

std::vector<std::string> EditorDocument::validate() const
{
	std::vector<std::string> out;
	bool spawnOk = false;
	if (const Tile* s = map.getTile(map.spawn)) {
		spawnOk = s->isWalkable(m_types);
	}
	if (!spawnOk) {
		out.push_back("Spawn " + map.spawn.str() + " is not walkable");
	}
	map.forEachTile([&](const Tile& t) {
		// tiles without ground (floating decorations) are allowed
		for (auto& it : t.items()) {
			if (!m_types.get(it.typeId)) {
				out.push_back(t.position().str() + ": unknown item " + std::to_string(it.typeId));
			}
			if (!it.transition) {
				continue;
			}
			const Tile* d = map.getTile(it.transition->dest);
			if (!d || !d->isWalkable(m_types)) {
				out.push_back(t.position().str() + ": transition target " + it.transition->dest.str() +
				              " is not walkable");
			} else if (d->transitionItem() && transitionTriggersOnStep(d->transitionItem()->transition->type)) {
				out.push_back(t.position().str() + ": transition target " + it.transition->dest.str() +
				              " is itself a transition (loop)");
			}
		}
	});
	std::sort(out.begin(), out.end());
	return out;
}

} // namespace g2d
