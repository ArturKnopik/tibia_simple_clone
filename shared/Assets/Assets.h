#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace g2d {

// A sprite animation of the asset index: `frames` consecutive cells of `sheet` starting at `index`.
struct AnimationType
{
	uint16_t id = 0;
	std::string name;
	std::string sheet;
	int index = 0;
	int frames = 1;
	int frameMilliseconds = 100;
};

// Creature look: for each direction (north, east, south, west) `frames` walk frames, starting at `index`.
struct OutfitType
{
	uint16_t id = 0;
	std::string name;
	std::string sheet;
	int index = 0;
	int frames = 1;
	int cell(int direction, int frame) const { return index + direction * frames + frame % frames; }
};

// Data/assets.json: the outfits, magic effects and missiles with their sprite cells and timing.
// The engine knows none of them by itself; server code, scripts and the client look them up by id or name.
class Assets
{
public:
	bool load(const std::filesystem::path& file, std::string& error);

	const OutfitType* outfit(uint16_t id) const { return find(m_outfits, id); }
	const AnimationType* effect(uint16_t id) const { return find(m_effects, id); }
	const AnimationType* missile(uint16_t id) const { return find(m_missiles, id); }
	std::optional<uint16_t> outfitId(const std::string& name) const { return idOf(m_outfits, name); }
	std::optional<uint16_t> effectId(const std::string& name) const { return idOf(m_effects, name); }
	std::optional<uint16_t> missileId(const std::string& name) const { return idOf(m_missiles, name); }
	const std::vector<OutfitType>& outfits() const { return m_outfits; }
	const std::vector<AnimationType>& effects() const { return m_effects; }
	const std::vector<AnimationType>& missiles() const { return m_missiles; }

	std::map<std::string, std::string> sheets; // sheet name -> image path relative to the data root
	int missileMillisecondsPerTile = 60;       // flight time of a missile per tile of distance
	uint32_t hash() const { return m_hash; }

private:
	template <class T>
	static const T* find(const std::vector<T>& list, uint16_t id)
	{
		for (const T& entry : list) {
			if (entry.id == id) {
				return &entry;
			}
		}
		return nullptr;
	}
	template <class T>
	static std::optional<uint16_t> idOf(const std::vector<T>& list, const std::string& name)
	{
		for (const T& entry : list) {
			if (entry.name == name) {
				return entry.id;
			}
		}
		return std::nullopt;
	}

	std::vector<OutfitType> m_outfits;
	std::vector<AnimationType> m_effects;
	std::vector<AnimationType> m_missiles;
	uint32_t m_hash = 0;
};

} // namespace g2d
