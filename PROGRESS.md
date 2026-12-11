# PROGRESS

## Done (session 1, 2026-12-08)

- **Stage 1 – build:** `build.ps1`/`build.bat` (all|client|server|editor|tests), CMake + vcpkg manifest (SFML 3.0.2, Boost.Asio 1.92, LuaJIT, sol2, imgui-sfml,
  nlohmann-json, gtest). All 4 executables build with MSVC 2022 (C++20, /W4).
- **Stage 2 – tile engine (now `Libraries/`):** `Position`, `Thing`, `ItemType`/`ItemTypes` (asset files listed by Data/assets.json),
  `Item` (actionId, transition, custom props), `Tile` (deterministic layered stack, creatures, flags),
  `Map` (sparse sectors, creature spatial index), `Viewport` (floors + perspective), map format v1 (JSON).
- **Stage 3 – networking/login:** `NetworkMessage` (add/get, uint32 opcode), framing with
  Adler-32 + fragmentation, async server, sessions, accounts.txt with plain-text passwords,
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
  item-type editor + save to the asset files, tileset import, overlays (collision, PZ, transitions, stack depth),
  validation of transitions.

- **GUI library (`Libraries/Gui/`, target `game_gui`, reusable, see `Libraries/Gui/README.md`):** widget tree (Widget, Gui, Window,
  Button, TextBox, Label, Panel, ProgressBar, TextLog, CheckBox, Slider, LabeledSlider, Column), anchors,
  focus/Tab, paste, password mask, dragging, HUD scale, widget ids + `findAs<T>`, `WidgetFactory` (JSON layouts,
  custom widget types). 17 headless tests in `Tests/test_gui.cpp`.
- **Client UI as components (`Client/Ui/`):** LoginScreen/LoginForm, Hud (InfoBar, StatusWindow, ChatWindow,
  MenuWindow, SettingsWindow).
- **Client settings (F10):** HUD scale, font size, window opacity, FPS display, names, health bars, vsync, FPS
  limit, saved in `Data/client_settings.json` (3 tests). Fullscreen (F11), zoom and F2/F3 overlays only in debug
  mode (`--debug` / `"debug": true`); normal mode uses an automatic zoom that fits the visible area.

- **Refactor + code style:** `.clang-format` in the repo root (Google based, 4 spaces, 140 columns,
  `InsertBraces: true`: every if/for/while body has braces). Applied to `Libraries/`, `Server/`, `MapEditor/`, `Tests/`
  (the client was refactored by hand). Long functions split into small ones: editor (`EditorApp.cpp` startup/files,
  `EditorInput.cpp` keys + tools, `EditorCanvas.cpp` floors + overlays, `EditorUi.cpp` panels, `EditorPopups.cpp`
  dialogs), `ScriptEngine::load` (sandbox/constants/creature API/game API/scripts), `Session::onMessage`
  (lobby vs game messages), `Game::tick`, `Game::enterWorld`, `Game::moveCreature` (relocate/step/teleport
  announcements), `Game::loadMonsters`, `monsterThink`, server `main`, `loadMap`/`saveMap`, `ItemTypes::load`,
  `AccountStore::parse`.
- **Draw order over doorways:** client and editor draw each tile in (y, x) order as: items bottom -> top, creatures,
  then that tile's "top" items (lintels). A wall on the right of a doorway now covers the lintel's side correctly
  (it used to be covered by a separate "all top items last" pass).

## Done (session 4, 2026-12-11) – mana and Lua spells

- **Mana:** `Player::mana`/`maxMana` (level based: 100 + 20 per level, saved in the player file, full for new
  characters and on level up). It regenerates together with health in the single player regeneration dispatcher
  task; `changeMana` keeps that task armed. The status window has a blue mana bar and `PlayerStats` (protocol v6)
  sends mana/maxMana.
- **Spells in Lua:** `Spell(words):register{level, mana, cooldown, range, area, minDamage, maxDamage, effect,
  missile, message}` (`Lua/lib/core.lua`, `Engine.registerSpell`, samples in `Lua/spells/attack.lua`). Saying the
  words in chat casts the spell: level, cooldown, mana and (for `range > 0`) the attack target are checked; mana is
  spent, the incantation is said, the missile/effect plays and every monster on the area tiles takes damage.
  `area` is a list of `{dx, dy}` offsets around the caster (`range = 0`) or the target; the default area is
  the caster's tile. Offensive spells are refused in protection zones (PvP is disabled).
- **Tests:** 81/81 (new: mana save/load + stats packet, spell cast/cooldown/mana/level checks, AoE hitting several
  monsters while leaving those outside the area alive).

## Done (session 3, 2026-12-09) – Lua world, assets, equipment

- **One global map:** `g_map` on the server; `Creature::map` replaced by `placed`.
- **JSON only for assets:** `Data/assets.json` is a manifest of asset files, each with any mix of `settings`, `sheets`,
  `items`, `outfits`, `effects`, `missiles` (generated by `tools/gen_assets.py`, merged and validated by `Assets`);
  sprites are exact sheet rectangles with per-element frames and `frameMs`; looping animations share one timer per
  (frame count, frame duration) group, `isSynchronised: false` instances start at a random frame; item decay
  (`decayTime`/`decayTo`) runs on the game dispatcher. The server checks effect/missile ids
  and gives Lua `EFFECT_*`, `MISSILE_*`, `OUTFIT_*`. Server config is `Server/config/config.lua`; saves are Lua files.
- **Lua script objects** (`Lua/lib/core.lua`): `CreatureEvent` with per-creature `registerEvent`, `GlobalEvent`,
  `TalkAction`, `Spell`, `Action`, `MoveEvent`, `EventCallback`, `MonsterType`, `ItemType`, `Spawn`.
- **Monsters and spawns in Lua:** `Lua/monsters/*.lua`, `Lua/world/spawns.lua` (several monster types per spawn);
  monsters chase anywhere and are teleported home beyond `monsterLeashDistance` (50).
- **Equipment:** 8 slots, protocol v4 (`EquipmentContent/Slot`, `ItemLocationType::Equipment`, extended
  `PlayerStats`); item attributes from Lua (`Lua/items/equipment.lua`): short sword, wooden shield, leather
  helmet/armor/legs/boots, ring of vitality (level 2, via `onEquip` callback). Paper doll in the inventory window,
  attack/defense/armor/speed in the status window; speed changes walking speed, `maxHealth` the health pool.
- Healing items are Lua actions (`healAmount` removed). Map scripts removed (map JSON has no `script` field).
- Tests: 70/70 (new: equipment + stats + save, asset index).
- Old `Data/players/*.json` saves are not read any more (the local ones were converted to `.lua`).

## Done (session 2, 2026-12-09) – refactor

- **Naming:** every member uses the `m_` prefix with descriptive names (`m_network`, `m_document`, ...).
- **GUI per file:** Gui widgets and client UI classes in one header/source each; new `ItemSlot`, `ItemGrid`
  (drag & drop with preview, Shift half / Ctrl one), `InventoryWindow`, chat pin/unpin.
- **TaskDispatcher:** `Libraries/Core` (`Core/TaskDispatcher.h`) (one-shot and recurring tasks, cancel, run by `Game::tick`);
  every timed game task goes through it: world phases, player auto-attacks, regeneration, item decay and Lua
  timers. Monsters check their attacks in their own think cycle.
- **World/chunks:** unbounded maps, 32x32 chunks loaded lazily and unloaded when idle, `permanentChunks`
  (map JSON, editor key K, Lua API), `chunkUnloadDelaySeconds`.
- **Stacks + inventory:** `maxStack`/`defaultMaxStack` (100), many items and stacks per tile, `Inventory`
  (move/split/merge/swap), protocol v3 (`MoveItem`, `UseInventoryItem`, `InventoryContent/Slot`), potions/apples heal.
- **Distance effects:** missiles for ranged attacks (Cave Spider: energy bolt) and Lua, client-side rotation and animation.
- **AI:** monsters/NPCs nobody can see skip their AI.
- **Input:** `InputAction` mapping; right button = use/attack, left button = drag items.
- **Window:** resizable only with the "Resizable window" setting; Release client has no console (logs to `client.log`).
- **Enums instead of magic values:** `MessageType`, `EffectType`, `MissileType`, `ItemLocationType`,
  `NET_ITEM_*` flags, animation timing constants.
- **Fixed:** saved characters failed to load (range-for over `j.value(...).items()` iterated a destroyed temporary),
  so they restarted at the spawn without their storage.
- Tests: 62/62 (scheduler, chunks, stacks, inventory, inventory drag/drop/use + relog, unseen AI + missiles,
  missile timing, settings).

## Tested (all automated, `build\bin\Release\Tests.exe` – 81/81 pass)

- Unit: tile stack order, walkability, sparse map + creature index, viewport rules, map save/load,
  NetworkMessage, fragmentation + checksum, area encode/decode, accounts parsing/auth.
- Pathfinding: detour around a wall, unreachable target, already at goal.
- Combat end-to-end: wolf paths around the house wall and attacks; player kills a rat (target
  confirm/clear, damage text, health updates, experience, corpse); NPC attack refused; death resets
  position/health and costs 10% experience; stairs produce a cross-floor walk without effects.
- End-to-end over real TCP with 2 clients: login (wrong password / unknown login give the same message,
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
3. Containers (bags/chests) reusing `ItemGrid`, equipment slots.
4. Combat follow-ups: loot tables, player chase/follow, monster flee/kite, PvP rules.
5. SQLite account/player storage behind the AccountStore interface.
6. Linux build check (code is portable; needs CI).
7. Editor: multi-tile selection move, brush auto-borders, cross-map transition picker.
