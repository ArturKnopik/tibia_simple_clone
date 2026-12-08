// Startup, main loop, map file handling and small shared helpers of the editor.
#include "EditorApp.h"

#include <imgui-SFML.h>
#include <imgui.h>

#include <algorithm>
#include <cstdio>

#include "Core/Log.h"

namespace g2d {

namespace {
constexpr float T = EDITOR_TILE;
constexpr int SCREENSHOT_FRAME = 30;
}  // namespace

EditorApp::EditorApp(std::filesystem::path root) : root_(std::move(root)) {}

int EditorApp::run(const std::string& openFile, const std::string& screenshot) {
    if (!init(openFile)) {
        return 1;
    }
    if (!screenshot.empty()) {
        prepareScreenshot();
    }
    int frames = 0;
    while (window_.isOpen()) {
        frame();
        if (!screenshot.empty() && saveScreenshotIfDue(screenshot, ++frames)) {
            window_.close();
        }
        window_.display();
    }
    ImGui::SFML::Shutdown();
    return 0;
}

bool EditorApp::init(const std::string& openFile) {
    std::string err;
    if (!types_.load(root_ / "Data" / "items.json", err) || !atlas_.load(types_, root_, err)) {
        log::error("Cannot load item types: {}", err);
        return false;
    }
    window_.create(sf::VideoMode({1600, 900}), "Game2D Map Editor");
    window_.setFramerateLimit(60);
    if (!ImGui::SFML::Init(window_)) {
        return false;
    }
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    // imgui-sfml built against imgui 1.92 ignores Init's loadDefaultFont, and its Update() asserts
    // (debug builds) that a font exists - so add the default one ourselves.
    if (io.Fonts->Fonts.Size == 0) {
        io.Fonts->AddFontDefault();
    }
    view_ = sf::View(sf::FloatRect({0, 0}, sf::Vector2f(window_.getSize())));
    if (!openFile.empty()) {
        openMap(openFile);
    } else {
        doc_.newMap("newmap", "New Map", 64, 64, 1);
    }
    centerOn(doc_.map.spawn);
    floor_ = doc_.map.spawn.z;
    return true;
}

// Automated check: inspect the tower stairs with the collision overlay.
void EditorApp::prepareScreenshot() {
    selectedTile_ = Position{31, 6, 7};
    selectedItem_ = 1;
    tool_ = Tool::Inspect;
    showCollision_ = true;
    view_.setCenter({26 * T, 10 * T});
    validation_ = doc_.validate();
}

void EditorApp::frame() {
    while (const std::optional e = window_.pollEvent()) {
        ImGui::SFML::ProcessEvent(window_, *e);
        processEvent(*e);
    }
    ImGui::SFML::Update(window_, frameClock_.restart());
    handleCanvasMouse();
    drawUi();
    window_.clear(sf::Color(25, 25, 30));
    drawCanvas();
    ImGui::SFML::Render(window_);
}

bool EditorApp::saveScreenshotIfDue(const std::string& file, int frame) {
    if (frame != SCREENSHOT_FRAME) {
        return false;
    }
    sf::Texture tex(window_.getSize());
    tex.update(window_);
    (void)tex.copyToImage().saveToFile(file);
    return true;
}

// ------------------------------------------------------------------ files

void EditorApp::openMap(const std::filesystem::path& p) {
    std::string err;
    const auto full = p.is_absolute() ? p : root_ / p;
    if (!doc_.load(full, err)) {
        setMessage("Open failed: " + err);
        return;
    }
    floor_ = doc_.map.spawn.z;
    centerOn(doc_.map.spawn);
    selectedTile_.reset();
    hasSelection_ = false;
    validation_.clear();
    setMessage("Opened " + full.string());
}

void EditorApp::saveMap(bool saveAs) {
    if (saveAs || doc_.path.empty()) {
        std::snprintf(pathBuf_, sizeof(pathBuf_), "Maps/%s.json", doc_.map.id.c_str());
        openSaveAsPopup_ = true;
        return;
    }
    std::string err;
    if (doc_.save(doc_.path, err)) {
        setMessage("Saved " + doc_.path.string());
    } else {
        setMessage("Save failed: " + err);
    }
}

// ------------------------------------------------------------------ helpers

void EditorApp::centerOn(const Position& p) {
    view_.setCenter({p.x * T, p.y * T});
}

void EditorApp::setMessage(std::string m) {
    message_ = std::move(m);
    messageTime_.restart();
}

std::optional<Position> EditorApp::mouseTile() const {
    const sf::Vector2f wp = window_.mapPixelToCoords(sf::Mouse::getPosition(window_), view_);
    if (wp.x < 0 || wp.y < 0) {
        return std::nullopt;
    }
    const Position p{uint16_t(wp.x / T), uint16_t(wp.y / T), uint8_t(floor_)};
    if (!doc_.map.inBounds(p)) {
        return std::nullopt;
    }
    return p;
}

sf::Sprite EditorApp::itemSprite(const ItemType& t) const {
    static const sf::Texture empty;
    const sf::Texture* tex = atlas_.sheet(t.sprite.sheet);
    sf::Sprite s(tex ? *tex : empty);
    if (tex) {
        s.setTextureRect(atlas_.spriteRect(t));
    }
    return s;
}

EditorApp::TileRange EditorApp::selectionRange() const {
    return {std::min(selA_.x, selB_.x), std::min(selA_.y, selB_.y), std::max(selA_.x, selB_.x), std::max(selA_.y, selB_.y)};
}

}  // namespace g2d
