// Keyboard shortcuts, camera control and the canvas tools (brush, erase, select, inspect, spawn, flags).
#include <imgui.h>

#include <algorithm>

#include "EditorApp.h"

namespace g2d {

namespace {
constexpr float T = EDITOR_TILE;
constexpr float ZOOM_STEP = 1.15f;
constexpr float MIN_ZOOM = 0.15f;
constexpr float MAX_ZOOM = 6.f;
constexpr float KEY_SCROLL = T * 4;
}  // namespace

void EditorApp::processEvent(const sf::Event& e) {
    if (e.is<sf::Event::Closed>()) {
        window_.close();
    }
    if (const auto* r = e.getIf<sf::Event::Resized>()) {
        view_.setSize(sf::Vector2f(r->size) / zoom_);
    }
    if (const auto* w = e.getIf<sf::Event::MouseWheelScrolled>()) {
        onMouseWheel(*w);
    }
    if (const auto* m = e.getIf<sf::Event::MouseButtonPressed>()) {
        onMousePressed(*m);
    }
    if (const auto* m = e.getIf<sf::Event::MouseButtonReleased>()) {
        onMouseReleased(*m);
    }
    if (const auto* m = e.getIf<sf::Event::MouseMoved>()) {
        onMouseMoved(*m);
    }
    if (const auto* k = e.getIf<sf::Event::KeyPressed>()) {
        onKey(*k);
    }
}

void EditorApp::onMouseWheel(const sf::Event::MouseWheelScrolled& w) {
    if (ImGui::GetIO().WantCaptureMouse) {
        return;
    }
    zoom_ = std::clamp(zoom_ * (w.delta > 0 ? ZOOM_STEP : 1 / ZOOM_STEP), MIN_ZOOM, MAX_ZOOM);
    view_.setSize(sf::Vector2f(window_.getSize()) / zoom_);
}

void EditorApp::onMousePressed(const sf::Event::MouseButtonPressed& m) {
    if (m.button != sf::Mouse::Button::Middle || ImGui::GetIO().WantCaptureMouse) {
        return;
    }
    panning_ = true;
    panStart_ = m.position;
    panCenter_ = view_.getCenter();
}

void EditorApp::onMouseReleased(const sf::Event::MouseButtonReleased& m) {
    if (m.button == sf::Mouse::Button::Middle) {
        panning_ = false;
        return;
    }
    if (m.button != sf::Mouse::Button::Left && m.button != sf::Mouse::Button::Right) {
        return;
    }
    if (painting_) {
        doc_.end();
        painting_ = false;
    }
    selecting_ = false;
}

void EditorApp::onMouseMoved(const sf::Event::MouseMoved& m) {
    if (panning_) {
        view_.setCenter(panCenter_ - sf::Vector2f(m.position - panStart_) / zoom_);
    }
}

void EditorApp::onKey(const sf::Event::KeyPressed& k) {
    if (ImGui::GetIO().WantTextInput) {
        return;
    }
    if (k.control && handleShortcut(k)) {
        return;
    }
    handleKey(k.code);
}

// Ctrl+key commands; returns false when the key is not a shortcut.
bool EditorApp::handleShortcut(const sf::Event::KeyPressed& k) {
    using K = sf::Keyboard::Key;
    const TileRange s = selectionRange();
    switch (k.code) {
        case K::Z:
            if (doc_.undo()) {
                setMessage("Undo");
            }
            return true;
        case K::Y:
            if (doc_.redo()) {
                setMessage("Redo");
            }
            return true;
        case K::S:
            saveMap(k.shift);
            return true;
        case K::C:
            if (hasSelection_) {
                doc_.copy(s.x0, s.y0, s.x1, s.y1, floor_);
                setMessage("Copied");
            }
            return true;
        case K::X:
            if (hasSelection_) {
                doc_.cut(s.x0, s.y0, s.x1, s.y1, floor_);
                setMessage("Cut");
            }
            return true;
        case K::V:
            if (const auto p = mouseTile()) {
                doc_.paste(*p);
                setMessage("Pasted at " + p->str());
            }
            return true;
        default:
            return false;
    }
}

void EditorApp::handleKey(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    switch (key) {
        case K::Delete:
            if (hasSelection_) {
                const TileRange s = selectionRange();
                doc_.erase(s.x0, s.y0, s.x1, s.y1, floor_);
            }
            break;
        case K::PageUp:
            floor_ = std::max(0, floor_ - 1);
            break;
        case K::PageDown:
            floor_ = std::min(MAX_Z, floor_ + 1);
            break;
        case K::B:
            tool_ = Tool::Brush;
            break;
        case K::E:
            tool_ = Tool::Erase;
            break;
        case K::S:
            tool_ = Tool::Select;
            break;
        case K::I:
            tool_ = Tool::Inspect;
            break;
        case K::P:
            tool_ = Tool::Spawn;
            break;
        case K::F:
            tool_ = Tool::Flags;
            break;
        case K::G:
            showGrid_ = !showGrid_;
            break;
        case K::Escape:
            hasSelection_ = false;
            pickingDest_ = false;
            break;
        case K::Left:
            view_.move({-KEY_SCROLL, 0});
            break;
        case K::Right:
            view_.move({KEY_SCROLL, 0});
            break;
        case K::Up:
            view_.move({0, -KEY_SCROLL});
            break;
        case K::Down:
            view_.move({0, KEY_SCROLL});
            break;
        default:
            break;
    }
}

// ------------------------------------------------------------------ canvas tools

void EditorApp::handleCanvasMouse() {
    if (ImGui::GetIO().WantCaptureMouse || !window_.hasFocus()) {
        return;
    }
    const bool left = sf::Mouse::isButtonPressed(sf::Mouse::Button::Left);
    const bool right = sf::Mouse::isButtonPressed(sf::Mouse::Button::Right);
    const auto p = mouseTile();
    if (!p || (!left && !right)) {
        return;
    }
    if (pickingDest_ && left) {
        pickDestination(*p);
        return;
    }
    switch (tool_) {
        case Tool::Brush:
        case Tool::Erase:
            applyPaint(*p, left);
            break;
        case Tool::Select:
            if (left) {
                applySelect(*p);
            }
            break;
        case Tool::Inspect:
            if (left) {
                applyInspect(*p);
            }
            break;
        case Tool::Spawn:
            if (left) {
                applySpawn(*p);
            }
            break;
        case Tool::Flags:
            applyFlags(*p, left);
            break;
    }
}

// Sets the destination of the selected item's transition to the clicked tile.
void EditorApp::pickDestination(const Position& p) {
    pickingDest_ = false;
    if (!selectedTile_ || selectedItem_ < 0) {
        return;
    }
    const Tile* t = doc_.map.getTile(*selectedTile_);
    if (!t || size_t(selectedItem_) >= t->items().size()) {
        return;
    }
    Item it = t->items()[selectedItem_];
    if (!it.transition) {
        it.transition = Transition{TransitionType::Teleport, p, ""};
    }
    it.transition->dest = p;
    it.transition->destMap.clear();
    doc_.replaceItem(*selectedTile_, selectedItem_, it);
    setMessage("Transition destination set to " + p.str());
}

// Starts one undo step for the whole mouse stroke.
void EditorApp::beginStroke(const char* label) {
    if (!painting_) {
        doc_.begin(label);
        painting_ = true;
    }
}

void EditorApp::forEachBrushTile(const Position& center, const std::function<void(const Position&)>& fn) {
    const int r = brushSize_ - 1;
    for (int dx = -r / 2; dx <= r - r / 2; ++dx) {
        for (int dy = -r / 2; dy <= r - r / 2; ++dy) {
            const int x = center.x + dx, y = center.y + dy;
            if (x < 0 || y < 0) {
                continue;
            }
            const Position q{uint16_t(x), uint16_t(y), center.z};
            if (doc_.map.inBounds(q)) {
                fn(q);
            }
        }
    }
}

void EditorApp::applyPaint(const Position& p, bool left) {
    const bool place = tool_ == Tool::Brush && left;
    beginStroke(place ? "paint" : "erase");
    if (place) {
        forEachBrushTile(p, [&](const Position& q) { doc_.placeItem(q, Item(brushItem_)); });
    } else {
        forEachBrushTile(p, [&](const Position& q) { doc_.removeTopItem(q); });
    }
}

void EditorApp::applySelect(const Position& p) {
    if (!selecting_) {
        selecting_ = true;
        selA_ = p;
        hasSelection_ = true;
    }
    selB_ = p;
}

void EditorApp::applyInspect(const Position& p) {
    if (selectedTile_ != p) {
        selectedTile_ = p;
        selectedItem_ = -1;
    }
}

void EditorApp::applySpawn(const Position& p) {
    if (doc_.map.spawn == p) {
        return;
    }
    doc_.map.spawn = p;
    doc_.dirty = true;
    setMessage("Spawn set to " + p.str());
}

// Left button sets the flag brush, right button clears it.
void EditorApp::applyFlags(const Position& p, bool left) {
    beginStroke("flags");
    const Tile* t = doc_.map.getTile(p);
    const uint8_t f = t ? t->flags : 0;
    doc_.setFlags(p, left ? uint8_t(f | flagBrush_) : uint8_t(f & ~flagBrush_));
}

}  // namespace g2d
