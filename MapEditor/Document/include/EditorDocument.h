#pragma once
#include "Map/Map.h"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace g2d {

// Editable map document: all modifications go through here so they can be undone/redone.
// UI-independent (unit-tested).
class EditorDocument
{
public:
	explicit EditorDocument(const ItemTypes& types) : m_types(types) {}

	Map map;
	std::filesystem::path path;
	bool dirty = false;

	// Starts an empty world; fillWidth x fillHeight tiles from (0,0) get `fillGround` (0 = none).
	void newMap(const std::string& id, const std::string& name, uint16_t fillWidth, uint16_t fillHeight,
	            uint16_t fillGround, uint8_t z = SURFACE_Z);
	bool load(const std::filesystem::path& file, std::string& error);
	bool save(const std::filesystem::path& file, std::string& error);

	// Grouping: everything between begin/end becomes one undo step (e.g. one brush stroke).
	void begin(const std::string& label);
	void end();

	bool placeItem(const Position& position, const Item& item); // ground replaces; avoids stacking duplicates
	bool removeTopItem(const Position& position);
	bool removeItemAt(const Position& position, size_t index);
	bool shiftItem(const Position& position, size_t index, int delta);
	bool replaceItem(const Position& position, size_t index, const Item& item); // edit properties
	bool setFlags(const Position& position, uint8_t flags);
	bool clearTile(const Position& position);
	// Permanent chunks are saved with the map; the server never unloads them.
	void setChunkPermanent(ChunkKey chunk, bool permanent);

	bool undo();
	bool redo();
	bool canUndo() const { return !m_undo.empty(); }
	bool canRedo() const { return !m_redo.empty(); }
	std::string undoLabel() const { return m_undo.empty() ? "" : m_undo.back().label; }

	// Clipboard (rectangle on one floor)
	void copy(int minX, int minY, int maxX, int maxY, int z);
	void cut(int minX, int minY, int maxX, int maxY, int z);
	void erase(int minX, int minY, int maxX, int maxY, int z);
	void paste(const Position& at);
	bool hasClipboard() const { return !m_clipboard.empty(); }

	// Problems such as transitions pointing at non-walkable tiles.
	std::vector<std::string> validate() const;

private:
	struct TileState
	{
		bool exists = false;
		std::vector<Item> items;
		uint8_t flags = 0;
		bool operator==(const TileState&) const = default;
	};
	struct Change
	{
		Position position;
		TileState before, after;
	};
	struct Op
	{
		std::string label;
		std::vector<Change> changes;
	};
	struct ClipTile
	{
		int deltaX, deltaY;
		std::vector<Item> items;
		uint8_t flags;
	};

	TileState capture(const Position& position) const;
	void apply(const Position& position, const TileState& state);
	Tile* touch(const Position& position, bool create); // records the before-state and returns the tile
	void autoBegin();
	void autoEnd();

	const ItemTypes& m_types;
	std::vector<Op> m_undo, m_redo;
	std::optional<Op> m_current;
	std::unordered_map<Position, size_t, PositionHash> m_touched;
	int m_depth = 0;
	bool m_automaticOperation = false;
	std::vector<ClipTile> m_clipboard;
	static constexpr size_t MAX_UNDO = 300;
};

} // namespace g2d
