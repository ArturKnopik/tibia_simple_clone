// Keyboard / mouse handling, walking, targeting and the --script automation of the game client.
#include <algorithm>
#include <cmath>

#include "GameClient.h"

namespace g2d {

namespace {

int chebyshev(const Position& a, const Position& b) {
    return std::max(std::abs(int(a.x) - int(b.x)), std::abs(int(a.y) - int(b.y)));
}

}  // namespace

void GameClient::handleEvent(const sf::Event& e) {
    if (e.is<sf::Event::Closed>()) {
        window_.close();
        return;
    }
    if (const auto* r = e.getIf<sf::Event::Resized>()) {
        window_.setView(sf::View(sf::FloatRect({0.f, 0.f}, {float(r->size.x), float(r->size.y)})));
        gui_.setViewSize(sf::Vector2f(r->size));
        return;
    }
    if (gui_.handleEvent(e)) {
        return;  // used by a widget (button, text box, window drag)
    }
    if (state_ == State::InGame) {
        handleGameInput(e);
    } else {
        handleLoginInput(e);
    }
}

// Keys the login widgets did not use.
void GameClient::handleLoginInput(const sf::Event& e) {
    const auto* k = e.getIf<sf::Event::KeyPressed>();
    if (!k) {
        return;
    }
    if (k->code == sf::Keyboard::Key::Escape) {
        window_.close();
    } else if (k->code == sf::Keyboard::Key::Enter && state_ == State::Login) {
        startLogin();
    }
}

// ------------------------------------------------------------------ in game

void GameClient::handleGameInput(const sf::Event& e) {
    if (handleMouse(e)) {
        return;
    }
    if (const auto* k = e.getIf<sf::Event::KeyPressed>()) {
        handleGameKey(k->code);
    }
}

// Returns true when the event was a mouse event (wheel zoom, left click attack, right click use).
bool GameClient::handleMouse(const sf::Event& e) {
    if (const auto* w = e.getIf<sf::Event::MouseWheelScrolled>()) {
        if (debugMode()) {
            changeZoom(w->delta > 0 ? 0.25f : -0.25f);
        }
        return true;
    }
    const auto* m = e.getIf<sf::Event::MouseButtonPressed>();
    if (!m) {
        return false;
    }
    if (!inGameFrame(m->position)) {
        return true;  // the covered area around the game frame does nothing
    }
    if (m->button == sf::Mouse::Button::Left) {
        const ClientCreature* c = creatureAt(m->position);
        if (c && c->info.type == CreatureType::Monster) {
            attack(c->info.id == world_->attackTarget ? 0 : c->info.id);
        }
    } else if (m->button == sf::Mouse::Button::Right) {
        useAt(m->position);
    }
    return true;
}

void GameClient::sendChat(const std::string& text) {
    if (text.empty() || !net_) {
        return;
    }
    auto w = message(ClientOp::Say);
    w.addString(text);
    net_->send(std::move(w));
}

// Debug zoom; starts from the automatic zoom.
void GameClient::changeZoom(float delta) {
    const float current = debug_.zoom > 0.f ? debug_.zoom : viewZoom_;
    DebugOptions d = debug_;
    d.zoom = std::clamp(std::round((current + delta) * 4.f) / 4.f, 0.5f, 4.f);
    setDebugOptions(d);
}

void GameClient::logout() {
    if (net_ && state_ == State::InGame) {
        net_->send(message(ClientOp::Logout));
    }
}

// F2/F3, zoom and fullscreen exist only in debug mode. Returns true when the key was one of them.
bool GameClient::handleDebugKey(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    if (!debugMode()) {
        return false;
    }
    DebugOptions d = debug_;
    switch (key) {
        case K::F2:
            d.stackView = !d.stackView;
            break;
        case K::F3:
            d.collision = !d.collision;
            break;
        case K::Equal:
        case K::Add:
            changeZoom(0.25f);
            return true;
        case K::Hyphen:
        case K::Subtract:
            changeZoom(-0.25f);
            return true;
        case K::F11: {
            ClientSettings s = settings_;
            s.fullscreen = !s.fullscreen;
            setSettings(s);
            saveClientSettings();
            return true;
        }
        default:
            return false;
    }
    setDebugOptions(d);
    return true;
}

void GameClient::handleGameKey(sf::Keyboard::Key key) {
    using K = sf::Keyboard::Key;
    if (handleDebugKey(key)) {
        return;
    }
    switch (key) {
        case K::Enter:
            focusChat();
            break;
        case K::F10:
            toggleSettings();
            break;
        case K::E:
            useInFront();
            break;
        case K::Space:
            targetNearest();
            break;
        case K::Escape:
            if (closeSettings()) {
                break;
            }
            if (world_->attackTarget) {
                attack(0);
            } else {
                logout();
            }
            break;
        default:
            break;
    }
}

// Uses the tile the player faces, or the own tile when it holds something usable (ladder, action item).
void GameClient::useInFront() {
    const ClientCreature* self = world_->self();
    if (!self) {
        return;
    }
    Position target = self->pos.moved(self->info.dir);
    if (const NetTile* own = world_->tile(self->pos)) {
        const bool usable = std::any_of(own->items.begin(), own->items.end(), [](const NetItem& it) { return (it.flags & 3) != 0; });
        if (usable) {
            target = self->pos;
        }
    }
    auto w = message(ClientOp::Use);
    w.addPosition(target);
    net_->send(std::move(w));
}

void GameClient::useAt(sf::Vector2i pixel) {
    const sf::Vector2f wp = window_.mapPixelToCoords(pixel, worldView_);
    const Position p{uint16_t(std::max(0.f, std::floor(wp.x / TILE_PX))), uint16_t(std::max(0.f, std::floor(wp.y / TILE_PX))),
                     world_->center.z};
    auto w = message(ClientOp::Use);
    w.addPosition(p);
    net_->send(std::move(w));
}

// ------------------------------------------------------------------ walking

std::optional<Direction> GameClient::pressedDirection() const {
    using K = sf::Keyboard::Key;
    auto down = [](K a, K b) { return sf::Keyboard::isKeyPressed(a) || sf::Keyboard::isKeyPressed(b); };
    if (down(K::Up, K::W)) {
        return Direction::North;
    }
    if (down(K::Down, K::S)) {
        return Direction::South;
    }
    if (down(K::Left, K::A)) {
        return Direction::West;
    }
    if (down(K::Right, K::D)) {
        return Direction::East;
    }
    return std::nullopt;
}

void GameClient::updateMovement() {
    if (gui_.focused() || !window_.hasFocus()) {  // typing into a text box
        return;
    }
    const std::optional<Direction> dir = pressedDirection();
    if (!dir) {
        return;
    }
    const auto now = ClientClock::now();
    if (world_->walkPending && now - world_->walkSentAt < std::chrono::seconds(1)) {
        return;
    }
    const ClientCreature* self = world_->self();
    if (!self || self->walkProgress(now) < 0.8f) {
        return;
    }
    const bool ctrl = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) || sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RControl);
    sendWalk(*dir, ctrl);
}

void GameClient::sendWalk(Direction d, bool turnOnly) {
    auto w = message(turnOnly ? ClientOp::Turn : ClientOp::Walk);
    w.addByte(uint8_t(d));
    net_->send(std::move(w));
    world_->walkPending = !turnOnly;
    world_->walkSentAt = ClientClock::now();
}

// --script: one command every 350 ms (w/a/s/d walk, c collision overlay, k stack view, z zoom out, o settings).
void GameClient::runScript() {
    const auto now = ClientClock::now();
    if (scriptPos_ >= opts_.script.size() || now < nextScriptAt_ || now - enteredAt_ < std::chrono::seconds(1)) {
        return;
    }
    const char c = opts_.script[scriptPos_++];
    nextScriptAt_ = now + std::chrono::milliseconds(350);
    switch (c) {
        case 'w':
            sendWalk(Direction::North, false);
            break;
        case 's':
            sendWalk(Direction::South, false);
            break;
        case 'a':
            sendWalk(Direction::West, false);
            break;
        case 'd':
            sendWalk(Direction::East, false);
            break;
        case 'c':
            debug_.collision = !debug_.collision;
            break;
        case 'k':
            debug_.stackView = !debug_.stackView;
            break;
        case 'z':
            changeZoom(-0.5f);
            break;
        case 'o':
            toggleSettings();
            break;
        default:
            break;
    }
}

// ------------------------------------------------------------------ targeting

const ClientCreature* GameClient::creatureAt(sf::Vector2i pixel) const {
    const sf::Vector2f wp = window_.mapPixelToCoords(pixel, worldView_) / float(TILE_PX);
    const auto now = ClientClock::now();
    const float viewerZ = float(world_->center.z);
    const sf::Vector2f shift = sf::Vector2f(viewerZ, viewerZ) + sf::Vector2f(CREATURE_OFFSET, CREATURE_OFFSET) / float(TILE_PX);
    const ClientCreature* best = nullptr;
    float bestY = -1e9f;
    for (auto& [id, c] : world_->creatures()) {
        if (id == world_->selfId || c.pos.z != world_->center.z) {
            continue;
        }
        const sf::Vector2f d = creatureDrawPos(c, now) - shift;
        const bool inside = wp.x >= d.x - 0.1f && wp.x <= d.x + 1.1f && wp.y >= d.y - 0.25f && wp.y <= d.y + 1.1f;
        if (inside && d.y > bestY) {  // the front-most creature wins
            best = &c;
            bestY = d.y;
        }
    }
    return best;
}

void GameClient::attack(uint32_t id) {
    if (!net_) {
        return;
    }
    world_->attackTarget = id;  // optimistic; the server confirms or clears it
    auto w = message(ClientOp::Attack);
    w.add<uint32_t>(id);
    net_->send(std::move(w));
}

void GameClient::targetNearest() {
    const ClientCreature* self = world_->self();
    if (!self) {
        return;
    }
    const ClientCreature* best = nullptr;
    int bestDistance = 1000;
    for (auto& [id, c] : world_->creatures()) {
        if (c.info.type != CreatureType::Monster || c.pos.z != self->pos.z || id == world_->attackTarget) {
            continue;
        }
        const int d = chebyshev(c.pos, self->pos);
        if (d < bestDistance) {
            bestDistance = d;
            best = &c;
        }
    }
    if (best) {
        attack(best->info.id);
    } else if (!world_->attackTarget) {
        world_->addChat("No monsters in sight.", 0);
    }
}

}  // namespace g2d
