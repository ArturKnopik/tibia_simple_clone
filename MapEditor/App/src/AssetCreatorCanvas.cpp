// Asset Creator preview: the image with zoom and pan, the frame selection edited with the mouse, and the
// animated preview of the selected frames.
#include "AssetCreatorWindow.h"

#include <algorithm>
#include <cmath>
#include <imgui.h>

namespace g2d {

namespace {

constexpr float MIN_ZOOM = 0.25f;
constexpr float MAX_ZOOM = 32.f;
constexpr float ZOOM_STEP = 1.25f;
constexpr float HANDLE_SCREEN_PIXELS = 6.f;  // grab distance around the selection edges
constexpr float CHECKER_SCREEN_PIXELS = 12.f;
constexpr float MIN_GRID_SCREEN_PIXELS = 4.f; // finer grids are not drawn
const ImU32 CANVAS_BACKGROUND = IM_COL32(30, 30, 36, 255);
const ImU32 CHECKER_LIGHT = IM_COL32(78, 78, 84, 255);
const ImU32 CHECKER_DARK = IM_COL32(58, 58, 64, 255);
const ImU32 GRID_COLOR = IM_COL32(255, 255, 255, 40);
const ImU32 DIM_COLOR = IM_COL32(0, 0, 0, 110);
const ImU32 FIRST_FRAME_COLOR = IM_COL32(255, 210, 0, 255);
const ImU32 FRAME_COLOR = IM_COL32(255, 150, 40, 230);
const ImU32 OUTSIDE_COLOR = IM_COL32(255, 70, 60, 255);
const ImU32 STAGED_COLOR = IM_COL32(80, 200, 255, 150);

ImTextureID textureId(const sf::Texture& texture) { return ImTextureID(texture.getNativeHandle()); }

void drawChecker(ImDrawList* drawList, ImVec2 from, ImVec2 to, ImVec2 alignment)
{
	drawList->AddRectFilled(from, to, CHECKER_DARK);
	const float cell = CHECKER_SCREEN_PIXELS;
	const float startX = alignment.x + std::floor((from.x - alignment.x) / cell) * cell;
	const float startY = alignment.y + std::floor((from.y - alignment.y) / cell) * cell;
	for (float y = startY; y < to.y; y += cell) {
		for (float x = startX; x < to.x; x += cell) {
			const int column = int(std::lround((x - alignment.x) / cell));
			const int row = int(std::lround((y - alignment.y) / cell));
			if ((column + row) % 2 == 0) {
				drawList->AddRectFilled(ImVec2(std::max(x, from.x), std::max(y, from.y)),
				                        ImVec2(std::min(x + cell, to.x), std::min(y + cell, to.y)), CHECKER_LIGHT);
			}
		}
	}
}

ImGuiMouseCursor cursorFor(SelectionHandle handle)
{
	switch (handle) {
	case SelectionHandle::Move:
		return ImGuiMouseCursor_ResizeAll;
	case SelectionHandle::Left:
	case SelectionHandle::Right:
		return ImGuiMouseCursor_ResizeEW;
	case SelectionHandle::Top:
	case SelectionHandle::Bottom:
		return ImGuiMouseCursor_ResizeNS;
	case SelectionHandle::TopLeft:
	case SelectionHandle::BottomRight:
		return ImGuiMouseCursor_ResizeNWSE;
	case SelectionHandle::TopRight:
	case SelectionHandle::BottomLeft:
		return ImGuiMouseCursor_ResizeNESW;
	default:
		return ImGuiMouseCursor_Arrow;
	}
}

} // namespace

void AssetCreatorWindow::drawPreviewToolbar()
{
	if (ImGui::Button("-")) {
		m_zoom = std::max(MIN_ZOOM, m_zoom / ZOOM_STEP);
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth(110);
	ImGui::SliderFloat("##zoom", &m_zoom, MIN_ZOOM, MAX_ZOOM, "%.2fx", ImGuiSliderFlags_Logarithmic);
	ImGui::SameLine();
	if (ImGui::Button("+")) {
		m_zoom = std::min(MAX_ZOOM, m_zoom * ZOOM_STEP);
	}
	ImGui::SameLine();
	if (ImGui::Button("Fit")) {
		m_fitRequested = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("1:1")) {
		m_zoom = 1.f;
	}
	ImGui::SameLine();
	ImGui::Checkbox("Grid", &m_showGrid);
	ImGui::SameLine();
	ImGui::Checkbox("Snap", &m_snapToGrid);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(80);
	if (ImGui::InputInt("Cell px", &m_gridSize, 8)) {
		m_gridSize = std::clamp(m_gridSize, 1, 256);
	}
}

void AssetCreatorWindow::drawPreviewCanvas()
{
	const SourceImage* image = currentImage();
	if (!image) {
		ImGui::Dummy(ImVec2(0, 20));
		ImGui::TextDisabled("Import an image or pick one from the project images on the left.");
		return;
	}
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImVec2 area = ImGui::GetContentRegionAvail();
	area.y -= ImGui::GetTextLineHeightWithSpacing();
	area = ImVec2(std::max(area.x, 1.f), std::max(area.y, 1.f));
	if (m_fitRequested) {
		fitImage(area, *image);
	}
	ImGui::InvisibleButton("##canvas", area,
	                       ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
	                           ImGuiButtonFlags_MouseButtonMiddle);
	handleCanvasInput(origin, area, *image);

	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const ImVec2 canvasEnd(origin.x + area.x, origin.y + area.y);
	const ImVec2 imageOrigin(origin.x + m_panX, origin.y + m_panY);
	const ImVec2 imageEnd(imageOrigin.x + float(image->info.width) * m_zoom,
	                      imageOrigin.y + float(image->info.height) * m_zoom);
	drawList->PushClipRect(origin, canvasEnd, true);
	drawList->AddRectFilled(origin, canvasEnd, CANVAS_BACKGROUND);
	const ImVec2 visibleFrom(std::max(imageOrigin.x, origin.x), std::max(imageOrigin.y, origin.y));
	const ImVec2 visibleTo(std::min(imageEnd.x, canvasEnd.x), std::min(imageEnd.y, canvasEnd.y));
	if (visibleFrom.x < visibleTo.x && visibleFrom.y < visibleTo.y) {
		drawChecker(drawList, visibleFrom, visibleTo, imageOrigin);
	}
	drawList->AddImage(textureId(*image->texture), imageOrigin, imageEnd);
	drawCanvasOverlay(imageOrigin, *image);
	drawList->PopClipRect();

	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const int pointerX = int(std::floor((mouse.x - imageOrigin.x) / m_zoom));
	const int pointerY = int(std::floor((mouse.y - imageOrigin.y) / m_zoom));
	ImGui::TextDisabled("%s  %ux%u   pointer %d,%d   left: select / move / resize, right or middle: pan, wheel: "
	                    "zoom, arrows: nudge",
	                    image->projectPath.c_str(), image->info.width, image->info.height, pointerX, pointerY);
}

void AssetCreatorWindow::handleCanvasInput(const ImVec2& origin, const ImVec2& area, const SourceImage& image)
{
	(void)area;
	ImGuiIO& io = ImGui::GetIO();
	const bool hovered = ImGui::IsItemHovered();
	const float pointerX = (io.MousePos.x - origin.x - m_panX) / m_zoom;
	const float pointerY = (io.MousePos.y - origin.y - m_panY) / m_zoom;

	if (hovered && io.MouseWheel != 0.f) {
		// zoom around the pointer: the pixel under it stays in place
		m_zoom = std::clamp(m_zoom * std::pow(ZOOM_STEP, io.MouseWheel), MIN_ZOOM, MAX_ZOOM);
		m_panX = io.MousePos.x - origin.x - pointerX * m_zoom;
		m_panY = io.MousePos.y - origin.y - pointerY * m_zoom;
	}
	if (ImGui::IsItemActive() &&
	    (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle))) {
		m_panX += io.MouseDelta.x;
		m_panY += io.MouseDelta.y;
	}
	const int snap = m_snapToGrid ? m_gridSize : 1;
	if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
		m_selectionTool.begin(m_draft.selection, pointerX, pointerY, HANDLE_SCREEN_PIXELS / m_zoom);
	}
	if (m_selectionTool.active()) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			// mouse edits stay on the image; typed values may go outside and are reported
			m_draft.selection =
			    clampToImage(m_selectionTool.drag(pointerX, pointerY, snap), int(image.info.width), int(image.info.height));
		} else {
			m_selectionTool.end();
		}
	}
	if (m_selectionTool.active()) {
		ImGui::SetMouseCursor(cursorFor(m_selectionTool.handle()));
	} else if (hovered) {
		ImGui::SetMouseCursor(
		    cursorFor(SelectionTool::hitTest(m_draft.selection, pointerX, pointerY, HANDLE_SCREEN_PIXELS / m_zoom)));
	}
	if (ImGui::IsWindowFocused() && !io.WantTextInput) {
		const int step = io.KeyShift ? snap : 1;
		if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
			nudgeSelection(-step, 0);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
			nudgeSelection(step, 0);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
			nudgeSelection(0, -step);
		}
		if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
			nudgeSelection(0, step);
		}
	}
}

void AssetCreatorWindow::drawCanvasOverlay(const ImVec2& imageOrigin, const SourceImage& image)
{
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	const auto toScreen = [&](float x, float y) { return ImVec2(imageOrigin.x + x * m_zoom, imageOrigin.y + y * m_zoom); };
	const float imageWidth = float(image.info.width), imageHeight = float(image.info.height);

	if (m_showGrid && float(m_gridSize) * m_zoom >= MIN_GRID_SCREEN_PIXELS) {
		for (int x = m_gridSize; x < int(image.info.width); x += m_gridSize) {
			drawList->AddLine(toScreen(float(x), 0), toScreen(float(x), imageHeight), GRID_COLOR);
		}
		for (int y = m_gridSize; y < int(image.info.height); y += m_gridSize) {
			drawList->AddLine(toScreen(0, float(y)), toScreen(imageWidth, float(y)), GRID_COLOR);
		}
	}

	// staged entries of this image
	for (size_t index = 0; index < m_staging.size(); ++index) {
		const AssetDraft& staged = m_staging[index];
		if (staged.imagePath != image.projectPath || (m_editingIndex && *m_editingIndex == index)) {
			continue;
		}
		for (const PixelRect& rect : staged.frameRects()) {
			drawList->AddRect(toScreen(float(rect.x), float(rect.y)), toScreen(float(rect.right()), float(rect.bottom())),
			                  STAGED_COLOR);
		}
		const PixelRect& first = staged.selection;
		drawList->AddText(toScreen(float(first.x) + 1.f, float(first.y)), STAGED_COLOR,
		                  ("#" + std::to_string(staged.id)).c_str());
	}

	// everything outside the selected frames is dimmed
	const PixelRect bounds = m_draft.frameBounds();
	const ImVec2 boundsFrom = toScreen(float(bounds.x), float(bounds.y));
	const ImVec2 boundsTo = toScreen(float(bounds.right()), float(bounds.bottom()));
	const ImVec2 imageFrom = toScreen(0, 0), imageTo = toScreen(imageWidth, imageHeight);
	drawList->AddRectFilled(imageFrom, ImVec2(imageTo.x, std::max(imageFrom.y, boundsFrom.y)), DIM_COLOR);
	drawList->AddRectFilled(ImVec2(imageFrom.x, std::min(imageTo.y, boundsTo.y)), imageTo, DIM_COLOR);
	drawList->AddRectFilled(ImVec2(imageFrom.x, std::max(imageFrom.y, boundsFrom.y)),
	                        ImVec2(std::max(imageFrom.x, boundsFrom.x), std::min(imageTo.y, boundsTo.y)), DIM_COLOR);
	drawList->AddRectFilled(ImVec2(std::min(imageTo.x, boundsTo.x), std::max(imageFrom.y, boundsFrom.y)),
	                        ImVec2(imageTo.x, std::min(imageTo.y, boundsTo.y)), DIM_COLOR);

	const std::vector<PixelRect> frames = m_draft.frameRects();
	for (size_t frame = frames.size(); frame-- > 0;) {
		const PixelRect& rect = frames[frame];
		const bool inside = rectInsideImage(rect, int(image.info.width), int(image.info.height));
		const ImU32 color = !inside ? OUTSIDE_COLOR : frame == 0 ? FIRST_FRAME_COLOR : FRAME_COLOR;
		const ImVec2 from = toScreen(float(rect.x), float(rect.y));
		const ImVec2 to = toScreen(float(rect.right()), float(rect.bottom()));
		drawList->AddRect(from, to, color, 0.f, 0, frame == 0 ? 2.f : 1.f);
		if (frames.size() > 1 && float(rect.width) * m_zoom >= 24.f) {
			drawList->AddText(ImVec2(from.x + 3.f, from.y + 2.f), color, std::to_string(frame + 1).c_str());
		}
	}
	// resize handles of the first frame
	const PixelRect& selection = m_draft.selection;
	const float handle = 3.f;
	const float left = float(selection.x), right = float(selection.right()), top = float(selection.y),
	            bottom = float(selection.bottom());
	const float middleX = (left + right) * 0.5f, middleY = (top + bottom) * 0.5f;
	const float handleX[] = {left, middleX, right, left, right, left, middleX, right};
	const float handleY[] = {top, top, top, middleY, middleY, bottom, bottom, bottom};
	for (int index = 0; index < 8; ++index) {
		const ImVec2 center = toScreen(handleX[index], handleY[index]);
		drawList->AddRectFilled(ImVec2(center.x - handle, center.y - handle), ImVec2(center.x + handle, center.y + handle),
		                        FIRST_FRAME_COLOR);
	}
}

void AssetCreatorWindow::fitImage(const ImVec2& area, const SourceImage& image)
{
	const float fit = std::min(area.x / float(image.info.width), area.y / float(image.info.height)) * 0.92f;
	m_zoom = std::clamp(fit >= 1.f ? std::floor(fit) : fit, MIN_ZOOM, MAX_ZOOM);
	m_panX = (area.x - float(image.info.width) * m_zoom) * 0.5f;
	m_panY = (area.y - float(image.info.height) * m_zoom) * 0.5f;
	m_fitRequested = false;
}

void AssetCreatorWindow::nudgeSelection(int deltaX, int deltaY)
{
	m_draft.selection.x += deltaX;
	m_draft.selection.y += deltaY;
}

void AssetCreatorWindow::drawFramePreview(float boxSize)
{
	const SourceImage* image = findImage(m_draft.imagePath);
	const ImVec2 from = ImGui::GetCursorScreenPos();
	const ImVec2 to(from.x + boxSize, from.y + boxSize);
	ImDrawList* drawList = ImGui::GetWindowDrawList();
	drawChecker(drawList, from, to, from);
	const std::vector<PixelRect> frames = m_draft.frameRects();
	size_t frame = 0;
	if (frames.size() > 1) {
		const int frameTime = std::max(MIN_FRAME_MILLISECONDS, m_draft.frameMilliseconds);
		frame = size_t(m_previewClock.getElapsedTime().asMilliseconds() / frameTime) % frames.size();
	}
	const PixelRect& rect = frames[frame];
	if (image && rect.width > 0 && rect.height > 0) {
		float scale = std::min(boxSize / float(rect.width), boxSize / float(rect.height));
		scale = scale >= 1.f ? std::floor(scale) : scale; // whole pixels while possible
		const float width = float(rect.width) * scale, height = float(rect.height) * scale;
		const ImVec2 imageFrom(from.x + (boxSize - width) * 0.5f, from.y + (boxSize - height) * 0.5f);
		const sf::Vector2f textureSize(image->texture->getSize());
		drawList->PushClipRect(from, to, true);
		drawList->AddImage(textureId(*image->texture), imageFrom, ImVec2(imageFrom.x + width, imageFrom.y + height),
		                   ImVec2(float(rect.x) / textureSize.x, float(rect.y) / textureSize.y),
		                   ImVec2(float(rect.right()) / textureSize.x, float(rect.bottom()) / textureSize.y));
		drawList->PopClipRect();
	}
	drawList->AddRect(from, to, IM_COL32(120, 120, 130, 255));
	ImGui::Dummy(ImVec2(boxSize, boxSize));
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::Text("Frame %zu / %zu", frame + 1, frames.size());
	ImGui::TextDisabled("%dx%d px", rect.width, rect.height);
	if (image && !rectInsideImage(m_draft.frameBounds(), int(image->info.width), int(image->info.height))) {
		ImGui::TextColored(ImVec4(1.f, 0.42f, 0.38f, 1.f), "Outside the\nimage!");
	}
	ImGui::EndGroup();
}

} // namespace g2d
