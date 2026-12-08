# PROGRESS

## Done (session 1, 2026-12-08)

- **Stage 1 – build:** `build.ps1`/`build.bat` (all|client|server|editor|tests), CMake + vcpkg manifest (SFML 3.0.2, Boost.Asio 1.92, LuaJIT, sol2, imgui-sfml,
  nlohmann-json, libsodium, gtest). All 4 executables build with MSVC 2022 (C++20, /W4).
- **Stage 2 – tile engine (`shared/`):** `Position`, `Thing`, `ItemType`/`ItemTypes` (Data/items.json),
  `Item` (actionId, transition, custom props), `Tile` (deterministic layered stack, creatures, flags),
  `Map` (sparse sectors, creature spatial index), `Viewport` (TFS floors + perspective), map format v1 (JSON).
- **Stage 3 – networking/login:** `NetworkMessage` (TFS-style add/get, uint32 opcode), framing with
  Adler-32 + fragmentation, async server, sessions, accounts.txt with Argon2id (dev-only `plain:`),
  login off the game thread, duplicate-login protection, rate limiting, protocol validation.
- **Stage 4 – map streaming:** MapDescription / MapSlice / FloorChange / MapChange / TileUpdate,
  CreatureAdd/Remove/Move/Turn/Say, CancelWalk, MagicEffect, TextMessage; spectator-based updates.
- **Stage 5 – client:** login screen, layered rendering per floor (ground..common, creatures, top,
  effects), upper floors hidden when covered, walk interpolation + animation, camera, zoom, names,
  speech, chat, collision overlay (F3), stack view (F2).
- **Stage 6 – LuaJIT:** events (startup/login/logout/move/enterMap/transition/say), actions
  (onStepIn/onUse by actionId), timers (addEvent/stopEvent), NPCs (onThink/onHear), quest storage,
  map scripts, sandbox (no io/os/dofile), errors logged not fatal, hot reload.
- **Stage 7 – map editor:** new/open/save/save-as, resize, palette, brush (sizes), erase, select +
  copy/cut/paste/delete, undo/redo (stroke = 1 step), zoom/pan, floors with lower/upper preview
  (same perspective as client), tile inspector (stack/render order, reorder, delete, flags),
  item properties (actionId, count, transition type/dest/map, pick destination on map, custom props),
  item-type editor + save items.json, tileset import, overlays (collision, PZ, transitions, stack depth),
  validation of transitions.

- **GUI library (`Gui/`, target `game_gui`, reusable, see `Gui/README.md`):** widget tree (Widget, Gui, Window,
  Button, TextBox, Label, Panel, ProgressBar, TextLog, CheckBox, Slider, LabeledSlider, Column), anchors,
  focus/Tab, paste, password mask, dragging, HUD scale, widget ids + `findAs<T>`, `WidgetFactory` (JSON layouts,
  custom widget types). 17 headless tests in `Tests/test_gui.cpp`.
- **Client UI as components (`Client/src/ui/`):** LoginScreen/LoginForm, Hud (InfoBar, StatusWindow, ChatWindow,
  MenuWindow, SettingsWindow).
- **Client settings (F10):** HUD scale, font size, window opacity, FPS display, names, health bars, vsync, FPS
  limit, saved in `Data/client_settings.json` (3 tests). Fullscreen (F11), zoom and F2/F3 overlays only in debug
  mode (`--debug` / `"debug": true`); normal mode uses an automatic zoom that fits the visible area.

- **Refactor + code style:** `.clang-format` in the repo root (Google based, 4 spaces, 140 columns,
  `InsertBraces: true`: every if/for/while body has braces). Applied to `shared/`, `Server/`, `MapEditor/`, `Tests/`
  (the client was refactored by hand). Long functions split into small ones: editor (`EditorApp.cpp` startup/files,
  `EditorInput.cpp` keys + tools, `EditorCanvas.cpp` floors + overlays, `EditorUi.cpp` panels, `EditorPopups.cpp`
  dialogs), `ScriptEngine::load` (sandbox/constants/creature API/game API/scripts), `Session::onMessage`
  (lobby vs game messages), `Game::tick`, `Game::enterWorld`, `Game::moveCreature` (relocate/step/teleport
  announcements), `Game::loadMonsters`, `monsterThink`, server `main`, `loadMap`/`saveMap`, `ItemTypes::load`,
  `AccountStore::parse`.
- **Draw order over doorways:** client and editor draw each tile in (y, x) order as: items bottom -> top, creatures,
  then that tile's "top" items (lintels). A wall on the right of a doorway now covers the lintel's side correctly
  (it used to be covered by a separate "all top items last" pass).

## Tested (all automated, `vstudio\bin\Release\Tests.exe` – 43/43 pass)

- Unit: tile stack order, walkability, sparse map + creature index, viewport rules, map save/load,
  NetworkMessage, fragmentation + checksum, area encode/decode, accounts parsing/auth.
- Pathfinding: detour around a wall, unreachable target, already at goal.
- Combat end-to-end: wolf paths around the house wall and attacks; player kills a rat (target
  confirm/clear, damage text, health updates, experience, corpse); NPC attack refused; death resets
  position/health and costs 10% experience; stairs produce a cross-floor walk without effects.
- End-to-end over real TCP with 2 clients: login (wrong password / unknown email give the same message,
  duplicate login rejected), full map on login, slices only while walking (slice < 1/4 full map),
  players see each other and each other's moves, wall collision + CancelWalk, stairs up/down (z 7<->6),
  hole down + ladder use (z 7<->8), portal to forest map and back, Lua storage/events/commands,
  script reload, protocol violation disconnects.
- Editor: undo/redo, stack editing, copy/paste/resize, validation, re-saved town identical,
  editor-made map with a portal loaded by the server.
- Manual/visual (screenshots via `--screenshot`): two clients see each other, NPCs, tower roof
  visible from outside and hidden inside, editor UI; oblique walls/tower, upper floor after stairs,
  rats attacking with damage text and HP bars, forest with goblins, editor with 2x2 sprites.

## Next

1. TLS (Boost.Asio ssl + OpenSSL) for login before any non-local deployment.
2. Client-side walk prediction with rollback (currently waits for server confirmation).
3. Moving/picking items (`movable` flag exists; protocol message not yet).
4. Combat follow-ups: loot/inventory, spells, player chase/follow, monster flee/kite, PvP rules.
5. SQLite account/player storage behind the AccountStore interface.
6. Linux build check (code is portable; needs CI).
7. Editor: multi-tile selection move, brush auto-borders, cross-map transition picker.
