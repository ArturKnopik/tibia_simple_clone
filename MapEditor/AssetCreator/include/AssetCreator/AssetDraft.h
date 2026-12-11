#pragma once
#include "Sprite/SpriteDefinition.h"

#include <algorithm>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace g2d {

// Rectangle in image pixels.
struct PixelRect
{
	int x = 0;
	int y = 0;
	int width = 32;
	int height = 32;
	int right() const { return x + width; }
	int bottom() const { return y + height; }
	bool operator==(const PixelRect&) const = default;
};

// True when the rectangle has a size and lies completely inside an image of the given size.
inline bool rectInsideImage(const PixelRect& rect, int imageWidth, int imageHeight)
{
	return rect.width > 0 && rect.height > 0 && rect.x >= 0 && rect.y >= 0 && rect.right() <= imageWidth &&
	       rect.bottom() <= imageHeight;
}

// One asset configured in the Asset Creator and waiting in its staging list. A draft is not part of any asset
// file until the list is committed (AssetCommitter).
//
// The selection is the rectangle of the first frame; further frames follow it to the right, wrapping to a new
// row after `frameColumns` frames (0 = all frames in one row).
struct AssetDraft
{
	std::string kind = "items"; // section key of the asset type (AssetKindRegistry)
	int id = 0;
	std::string name;
	std::string imagePath; // project-relative path of the image, inside Assets/ ("Assets/Imported/rabbit.png")
	PixelRect selection;
	int frameCount = 1;
	int frameColumns = 0;
	int frameMilliseconds = DEFAULT_FRAME_MILLISECONDS;
	bool isSynchronised = true;
	std::string targetFile; // asset file of a new asset, relative to Data/ ("" = the default file of the kind)
	nlohmann::ordered_json properties = nlohmann::ordered_json::object(); // kind specific (AssetKind)

	std::vector<PixelRect> frameRects() const
	{
		std::vector<PixelRect> rects;
		const int columns = frameColumns > 0 ? frameColumns : std::max(1, frameCount);
		for (int frame = 0; frame < std::max(1, frameCount); ++frame) {
			rects.push_back({selection.x + (frame % columns) * selection.width,
			                 selection.y + (frame / columns) * selection.height, selection.width, selection.height});
		}
		return rects;
	}
	// Bounding box of every frame.
	PixelRect frameBounds() const
	{
		PixelRect bounds = selection;
		for (const PixelRect& rect : frameRects()) {
			bounds.width = std::max(bounds.width, rect.right() - bounds.x);
			bounds.height = std::max(bounds.height, rect.bottom() - bounds.y);
		}
		return bounds;
	}
};

} // namespace g2d
