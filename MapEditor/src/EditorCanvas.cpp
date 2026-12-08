// Map canvas: floors (same draw order as the game client) and editor overlays.
#include <imgui.h>

#include <algorithm>
#include <format>

#include "EditorApp.h"

namespace g2d {

namespace {

constexpr float T = EDITOR_TILE;
constexpr int MAX_ELEVATION = 24;
constexpr float GRID_MIN_ZOOM = 0.4f;
constexpr float LABEL_MIN_ZOOM = 0.7f;
constexpr float DEPTH_MIN_ZOOM = 0.8f;

// Collects triangles for one texture and draws them when the texture changes, so the draw order
// of items is preserved even when neighbouring items live on different sprite sheets.
class SpriteBatch {
public:
    explicit SpriteBatch(sf::RenderTarget& target) : target_(target) {}
    ~SpriteBatch() { flush(); }

    sf::VertexArray& use(const sf::Texture* texture) {
        if (texture != texture_) {
            flush();
            texture_ = texture;
        }
        return vertices_;
    }

    void flush() {
        if (texture_ && vertices_.getVertexCount() > 0) {
            target_.draw(vertices_, sf::RenderStates(texture_));
        }
        vertices_.clear();
    }

private:
    sf::RenderTarget& target_;
    const sf::Texture* texture_ = nullptr;
    sf::VertexArray vertices_{sf::PrimitiveType::Triangles};
};

ImU32 imColor(sf::Color c) {
    return IM_COL32(c.r, c.g, c.b, 255);
}

sf::Color transitionColor(const Transition& tr, bool otherMap, int floor) {
    if (otherMap) {
        return {255, 120, 255, 220};
    }
    if (tr.dest.z != floor) {
        return {255, 220, 60, 220};
    }
    return {80, 200, 255, 220};
}

}  // namespace

struct OverlayMesh {
    sf::VertexArray quads{sf::PrimitiveType::Triangles};
    sf::VertexArray lines{sf::PrimitiveType::Lines};

    void quad(float x, float y, float w, float h, sf::Color c) {
        for (sf::Vector2f v : {sf::Vector2f{x, y}, {x + w, y}, {x + w, y + h}, {x, y}, {x + w, y + h}, {x, y + h}}) {
            quads.append(sf::Vertex{v, c});
        }
    }

    void line(sf::Vector2f a, sf::Vector2f b, sf::Color c) {
        lines.append(sf::Vertex{a, c});
        lines.append(sf::Vertex{b, c});
    }

    void frame(float x, float y, float size, sf::Color c) {
        line({x, y}, {x + size, y}, c);
        line({x + size, y}, {x + size, y + size}, c);
        line({x + size, y + size}, {x, y + size}, c);
        line({x, y + size}, {x, y}, c);
    }
};

void EditorApp::drawCanvas() {
    window_.setView(view_);
    const sf::FloatRect vis(view_.getCenter() - view_.getSize() / 2.f, view_.getSize());
    drawMapBounds();
    // neighbouring floors use the same perspective offset as the game client
    if (showLower_ && floor_ < MAX_Z) {
        drawFloor(floor_ + 1, -1, sf::Color(110, 110, 130, 255), vis);
    }
    drawFloor(floor_, 0, sf::Color::White, vis);
    if (showUpper_ && floor_ > 0) {
        drawFloor(floor_ - 1, 1, sf::Color(255, 255, 255, 90), vis);
    }
    drawOverlays(vis);
}

void EditorApp::drawMapBounds() {
    sf::RectangleShape bounds({doc_.map.width * T, doc_.map.height * T});
    bounds.setFillColor(sf::Color(40, 40, 48));
    bounds.setOutlineColor(sf::Color(120, 120, 140));
    bounds.setOutlineThickness(2.f / zoom_);
    window_.draw(bounds);
}

// Tiles of the map inside the visible rectangle, widened by `margin` and shifted by the floor offset.
EditorApp::TileRange EditorApp::visibleRange(sf::FloatRect vis, int margin, int offset) const {
    TileRange r;
    r.x0 = std::max(0, int(vis.position.x / T) - margin + offset);
    r.y0 = std::max(0, int(vis.position.y / T) - margin + offset);
    r.x1 = std::min(int(doc_.map.width) - 1, int((vis.position.x + vis.size.x) / T) + 1 + offset);
    r.y1 = std::min(int(doc_.map.height) - 1, int((vis.position.y + vis.size.y) / T) + 1 + offset);
    return r;
}

// One pass in (y, x) order. Per tile: the item stack bottom -> top with elevation, then that tile's
// "top" items (lintels, roof edges), so a later tile's wall correctly covers an earlier tile's lintel.
void EditorApp::drawFloor(int z, int offset, sf::Color tint, sf::FloatRect vis) {
    const int64_t ms = animClock_.getElapsedTime().asMilliseconds();
    const TileRange r = visibleRange(vis, 1, offset);
    SpriteBatch batch(window_);
    auto append = [&](const ItemType& type, sf::Vector2f pos) {
        atlas_.appendItem(batch.use(atlas_.sheet(type.sprite.sheet)), type, pos, ms, tint);
    };
    for (int y = r.y0; y <= r.y1; ++y) {
        for (int x = r.x0; x <= r.x1; ++x) {
            const Tile* t = doc_.map.getTile({uint16_t(x), uint16_t(y), uint8_t(z)});
            if (!t) {
                continue;
            }
            const sf::Vector2f base((x - offset) * T, (y - offset) * T);
            int elevation = 0;
            for (const Item& it : t->items()) {
                const ItemType* type = types_.get(it.typeId);
                if (!type || type->kind == ItemKind::Top) {
                    continue;
                }
                append(*type, base - sf::Vector2f(float(elevation), float(elevation)));
                elevation = std::min(MAX_ELEVATION, elevation + type->elevation);
            }
            for (const Item& it : t->items()) {
                const ItemType* type = types_.get(it.typeId);
                if (type && type->kind == ItemKind::Top) {
                    append(*type, base);
                }
            }
        }
    }
}

// ------------------------------------------------------------------ overlays

void EditorApp::drawOverlays(sf::FloatRect vis) {
    const TileRange r = visibleRange(vis, 0, 0);
    OverlayMesh mesh;
    if (showGrid_ && zoom_ > GRID_MIN_ZOOM) {
        addGrid(mesh, r);
    }
    addTileOverlays(mesh, r);
    addSpawnAndSelection(mesh);
    addCursor(mesh);
    window_.draw(mesh.quads);
    window_.draw(mesh.lines);
}

void EditorApp::addGrid(OverlayMesh& mesh, const TileRange& r) {
    const sf::Color g(255, 255, 255, 25);
    for (int x = r.x0; x <= r.x1 + 1; ++x) {
        mesh.line({x * T, r.y0 * T}, {x * T, (r.y1 + 1) * T}, g);
    }
    for (int y = r.y0; y <= r.y1 + 1; ++y) {
        mesh.line({r.x0 * T, y * T}, {(r.x1 + 1) * T, y * T}, g);
    }
}

void EditorApp::addTileOverlays(OverlayMesh& mesh, const TileRange& r) {
    for (int y = r.y0; y <= r.y1; ++y) {
        for (int x = r.x0; x <= r.x1; ++x) {
            const Tile* t = doc_.map.getTile({uint16_t(x), uint16_t(y), uint8_t(floor_)});
            if (!t) {
                continue;
            }
            if (showCollision_) {
                addCollision(mesh, *t, x, y);
            }
            if (showTransitions_) {
                addTransition(mesh, *t, x, y);
            }
            if (showOrder_ && zoom_ > DEPTH_MIN_ZOOM) {
                addStackDepth(*t, x, y);
            }
        }
    }
}

void EditorApp::addCollision(OverlayMesh& mesh, const Tile& t, int x, int y) {
    if (!t.isWalkable(types_)) {
        mesh.quad(x * T, y * T, T, T, sf::Color(255, 40, 40, 80));
    }
    if (t.flags & TILE_PROTECTION_ZONE) {
        mesh.quad(x * T + 4, y * T + 4, T - 8, T - 8, sf::Color(60, 255, 60, 60));
    }
}

// Marker, a line to a destination on the same floor and a text label.
void EditorApp::addTransition(OverlayMesh& mesh, const Tile& t, int x, int y) {
    const Item* item = t.transitionItem();
    if (!item) {
        return;
    }
    const Transition& tr = *item->transition;
    const bool other = !tr.destMap.empty() && tr.destMap != doc_.map.id;
    const sf::Color c = transitionColor(tr, other, floor_);
    mesh.quad(x * T + 2, y * T + 2, 8, 8, c);
    if (!other && tr.dest.z == floor_) {
        mesh.line({x * T + T / 2, y * T + T / 2}, {tr.dest.x * T + T / 2, tr.dest.y * T + T / 2}, c);
    }
    if (zoom_ > LABEL_MIN_ZOOM) {
        const sf::Vector2i sp = window_.mapCoordsToPixel({x * T, y * T - 14}, view_);
        const std::string label =
            std::format("{} -> {}{},{},{}", transitionTypeName(tr.type), other ? tr.destMap + " " : "", tr.dest.x, tr.dest.y, tr.dest.z);
        ImGui::GetForegroundDrawList()->AddText(ImVec2(float(sp.x), float(sp.y)), imColor(c), label.c_str());
    }
}

void EditorApp::addStackDepth(const Tile& t, int x, int y) {
    if (t.items().size() <= 1) {
        return;
    }
    const sf::Vector2i sp = window_.mapCoordsToPixel({x * T + 2, y * T + T - 14}, view_);
    ImGui::GetForegroundDrawList()->AddText(ImVec2(float(sp.x), float(sp.y)), IM_COL32(255, 255, 160, 255),
                                            std::to_string(t.items().size()).c_str());
}

void EditorApp::addSpawnAndSelection(OverlayMesh& mesh) {
    if (doc_.map.spawn.z == floor_) {
        mesh.quad(doc_.map.spawn.x * T + 10, doc_.map.spawn.y * T + 10, 12, 12, sf::Color(255, 255, 0, 220));
    }
    if (hasSelection_) {
        const TileRange s = selectionRange();
        mesh.quad(s.x0 * T, s.y0 * T, (s.x1 - s.x0 + 1) * T, (s.y1 - s.y0 + 1) * T, sf::Color(80, 160, 255, 60));
    }
    if (selectedTile_ && selectedTile_->z == floor_) {
        mesh.frame(selectedTile_->x * T, selectedTile_->y * T, T, sf::Color(255, 200, 0));
    }
}

void EditorApp::addCursor(OverlayMesh& mesh) {
    const auto p = mouseTile();
    if (!p || ImGui::GetIO().WantCaptureMouse) {
        return;
    }
    if (tool_ == Tool::Brush) {
        drawBrushGhost(*p);
    }
    mesh.quad(p->x * T, p->y * T, T, T, sf::Color(255, 255, 255, 40));
}

// Semi-transparent preview of the brush item under the cursor.
void EditorApp::drawBrushGhost(const Position& p) {
    const ItemType* type = types_.get(brushItem_);
    if (!type) {
        return;
    }
    sf::VertexArray ghost(sf::PrimitiveType::Triangles);
    atlas_.appendItem(ghost, *type, {p.x * T, p.y * T}, 0, sf::Color(255, 255, 255, 140));
    window_.draw(ghost, sf::RenderStates(atlas_.sheet(type->sprite.sheet)));
}

}  // namespace g2d
