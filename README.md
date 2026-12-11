# Game2D – 2D MMORPG engine (C++20 / SFML 3 / Boost.Asio / LuaJIT)

Three applications built from small component libraries (each a static library with public headers in
`include/` and the implementation in `src/`, see [Components](#components)):

| Target | Directory | What it is |
|---|---|---|
| `Server` | `Server/` | authoritative Boost.Asio TCP server, accounts, world, LuaJIT scripting |
| `Client` | `Client/` | SFML 3 client (rendering, camera, zoom, interpolation, floors) |
| `MapEditor` | `MapEditor/` | SFML 3 + Dear ImGui map editor |
| engine libraries | `Libraries/` | Core, Serialization, Sprite, Item, Map, Assets, Network, Protocol, Render, Gui |
| `Tests` | `Tests/` | GoogleTest unit + end-to-end tests |

## Requirements (Windows 10/11 x64)

* CMake 3.25+ and the MSVC compiler (Visual Studio 2022 or Build Tools 2022 with the **Desktop development with C++**
  workload).
* [vcpkg](https://github.com/microsoft/vcpkg) with the `VCPKG_ROOT` environment variable set
  (or pass `-VcpkgRoot <path>` to the build script).
* Optional: [OpenCppCoverage](https://github.com/OpenCppCoverage/OpenCppCoverage) for code coverage
  (`winget install OpenCppCoverage.OpenCppCoverage`), clang-format 19 for formatting.
* The scripts check their tools first; when one is missing they print what is missing and how to install it
  (`winget` / `choco` / `pip`) and exit with code 2.
* Dependencies are installed automatically on first configure from `vcpkg.json`
  (SFML 3, Boost.Asio, LuaJIT, sol2, Dear ImGui + imgui-sfml, nlohmann-json, GoogleTest).
  The first build takes a few minutes; later builds are incremental.

## Build

The build is plain CMake: `CMakePresets.json` defines the configuration (`default` -> `build/`, `coverage` ->
`build-coverage/`; `unix` / `unix-coverage` on Linux and macOS). The Windows presets pin the
`Visual Studio 17 2022` generator (MSBuild, multi-config), so an IDE opening the folder does not switch to Ninja, and the scripts only call `cmake --preset` / `cmake --build --preset`. Use `build.ps1` (or
`build.bat` from cmd); it finds CMake, configures if needed and builds in Release.

```powershell
.\build.ps1                  # all tools (Server, Client, MapEditor, Tests)
.\build.ps1 all
.\build.ps1 server
.\build.ps1 client
.\build.ps1 editor
.\build.ps1 tests            # builds Tests and runs them
.\build.ps1 client editor    # several targets at once
.\build.ps1 all -Test        # everything + run tests
.\build.ps1 all -Clean       # delete build/ and rebuild from scratch
.\build.ps1 all -Config Debug
```

Executables are written to `build\bin\Release\` (or `Debug\`). If PowerShell blocks the script, use
`build.bat` (same arguments) or run `powershell -ExecutionPolicy Bypass -File build.ps1`.

`build/` is generated — don't edit or commit it. To work in an IDE, open the project folder itself (Visual Studio
"Open Folder", VS Code with CMake Tools, CLion): they read `CMakePresets.json` directly.

Manual alternative:

```powershell
cmake --preset default
cmake --build --preset release
```

### Linux / macOS

`build.sh` is the bash counterpart of `build.ps1` (gcc or clang, vcpkg, preset `unix`, build directory `build/`). Missing tools are reported with `apt` / `dnf` / `pacman` / `brew` / `pip` install hints.

```bash
./build.sh all --test             # options: server client editor tests, --config Debug, --clean, --vcpkg-root <path>
```

## Code coverage

`tools/coverage.ps1` (Windows) and `tools/coverage.sh` (Linux) build `Tests` in Debug with `-DGAME2D_COVERAGE=ON`
in a separate `build-coverage/` directory, run the tests and write a report to `build-coverage/coverage/`:
`html/index.html`, `coverage.xml` (Cobertura), `summary.txt` (line coverage per module: Libraries, Server, Client,
MapEditor; tests and third-party code are not counted) and `tests.xml`.

| | Windows | Linux |
| --- | --- | --- |
| Instrumentation | MSVC Debug, full PDB (`/DEBUG:FULL`) | gcc/clang `--coverage` |
| Report tool | OpenCppCoverage | gcovr (`pip install gcovr`; clang via `llvm-cov gcov`) |

```powershell
.\tools\coverage.ps1                       # build, run, report
.\tools\coverage.ps1 -Open                 # ... and open the HTML report
.\tools\coverage.ps1 -NoBuild -Filter 'Tile*'
.\tools\coverage.ps1 -FailUnder 70         # exit 1 when total line coverage < 70 %
```

```bash
tools/coverage.sh --open                   # same options: --no-build, --filter, --fail-under, --clean, --out
```

Exit codes of all scripts: 0 ok, 1 build/test failure (or coverage below the threshold), 2 missing tools.

## Run

1. Start the server (from the project root or `build\bin\Release`; it finds the data root by itself):

   ```powershell
   build\bin\Release\Server.exe
   ```

2. Start one or more clients and log in:

   ```powershell
   build\bin\Release\Client.exe
   ```

3. Map editor:

   ```powershell
   build\bin\Release\MapEditor.exe Maps/town.json
   ```

### Test accounts

Stored in `Data/accounts.txt` as plain text (format `login|password|characterName[|outfit]`).
The login can be any text (case-insensitive) without `|`, control characters or surrounding spaces:

| Login | Password | Character |
|---|---|---|
| `a@a` | `a` | Knight |
| `b@b` | `b` | Mage |
| `player3@example.com` | `ThirdPassword789` | Ranger |

Characters (position, experience, storage, inventory, equipment) are saved to `Data/players/<name>.lua` on logout.

### Deployment

`deploy.bat` (or `.\deploy.ps1`) builds Release and copies everything needed to run into `deployment\`:
`Server\` (exe, DLLs incl. MSVC runtime, `config\config.lua`, `Data\`, `Maps\`, `Lua\`) and `Client\`
(exe, DLLs, `Assets\`, `Data\assets.json` + `Data\assets\` + `Data\items\`). Player saves, `accounts.txt` and `config.lua` already in
`deployment\` are kept on redeploy (`-Overwrite` replaces the last two). Other options: `-SkipBuild`, `-Zip`.

### Configuration

`Server/config/config.lua` (plain Lua assignments): bind address/port (default `127.0.0.1:7171`), the world map,
step speed, `monsterLeashDistance` (default 50), starter items, engine effects, idle timeout, login attempt limit. The server refuses non-loopback
clients unless `allowInsecureRemote` is set (there is no TLS yet). Other options:
`Server.exe --config <file> --port <n>`.

### Controls

**Client** (all bindings in `Client/Input/src/InputBindings.cpp`): arrows/WASD walk, Ctrl+arrow turn,
**right click** a monster to attack (again to stop) or anything else to use it (tile, inventory item), Space attacks
the nearest monster, `E` uses the tile in front, **left drag** moves items (inventory slot <-> slot, inventory <->
world tile, world tile -> tile; Shift = half the stack, Ctrl = one item), `I` inventory, Enter chat, F10 settings,
Esc close settings / stop attacking / logout. The map is drawn in a fixed 15:11 frame (zoom is automatic), centred left of
a fixed side panel on the right edge (Status, Inventory, Menu; its width follows the HUD scale). Ctrl+V / Shift+Insert pastes text into the login fields and chat (first line only, ASCII).
The chat (unless pinned) and settings windows can be dragged by their title bar; chat history scrolls with the mouse wheel.
The chat's **Pin/Unpin** button: pinned = fixed in the bottom-left corner, history always shown; unpinned = draggable,
collapses to the input line after 8 s without messages or typing.

**Settings (F10 / Menu -> Settings):** HUD scale, font size, window opacity, show FPS, **resizable window** (only
then the window can be resized/maximized, minimum 480x360), pin chat, show names, show health bars, vertical sync, FPS limit; saved to `Data/client_settings.json` when the window is closed and on exit.
**Debug mode** (`--debug` or `"debug": true` in that file) adds a Debug section and keys: fullscreen (F11),
zoom (mouse wheel, `+`/`-`), tile stack (F2), collision overlay (F3), and a detailed status line.
Chat commands: `!pos`, `!steps`, `!stats`. Options: `--host --port --login --password --autologin --debug`,
automation: `--script ddww --screenshot out.png` (script keys: w/a/s/d walk, c collision, k stack, z zoom out,
o settings; without `--autologin` the screenshot shows the login screen).

**Server console:** `reload` (Lua hot reload), `players`, `broadcast <text>`, `lua <code>`, `quit`.

**Map editor:** tools B brush, E erase, S select, I inspect, P spawn (player start), F tile flags,
M monster spawns; PgUp/PgDn floor, mouse wheel zoom, middle mouse pan, Ctrl+Z/Y undo/redo, Ctrl+C/X/V
copy/cut/paste, Del delete selection, Ctrl+S save. The server loads the map named by `map` in `config.lua`.

**Monster spawns in the editor:** the editor edits `Lua/world/spawns.lua` (spawns stay in Lua, not in the map
JSON). Every spawn of the current floor is drawn as its area (`2 * radius + 1` tiles wide) with a centre marker
and its monster list (View -> Monster spawns toggles them). In the *Monster spawns* panel or with the Monsters
tool (M, click inside a spawn) you select a spawn and change its centre (typed or *Pick center on map*), radius,
respawn time and comment, change monster counts, remove a monster type or add one from the types found in
`Lua/monsters/*.lua` (`MonsterType("Name")`); *Delete spawn* removes it. Clicking a tile outside every spawn
offers *Create spawn at* that tile. *Save spawns* (also File menu, and Ctrl+S when the spawns are modified)
writes the file; reload scripts on the server (`reload`) to apply it. Spawn edits are not part of undo/redo.
The editor reads the file by running it in a small Lua state whose `Spawn` only collects the tables, so it sees
exactly what the server sees (same defaults and limits, any formatting, even loops) and takes the comment lines
written directly above each `Spawn{...}` call from the call's line. Saving writes the file header (everything
before the first spawn), then every spawn in the canonical format with its comment; comments inside a spawn or
between spawns that are not directly above one are dropped. Before replacing the file the editor reads the
written text back and refuses to save when it would not give the same spawns (for example a loop around the
spawns), when a spawn has no monsters or names an unknown monster type - the cases the server would reject.

## Development workflow

Branches + pull requests to `main`, Conventional Commits, CI on every PR (`.github/workflows/ci.yml`:
clang-format check + Windows build of all apps + tests, test results and binaries as artifacts).
Details in [CONTRIBUTING.md](CONTRIBUTING.md); format code with `.\tools\format.ps1`, enable the
pre-commit format check with `git config core.hooksPath .githooks`.

## Project layout

```text
Libraries/     engine libraries, one folder per library (Core, Serialization, Sprite, Item, Map, Assets, Network,
               Protocol, Render, Gui - the GUI toolkit is independent of the game, see Libraries/Gui/README.md)
Server/        server components (Configuration, Accounts, ItemDecay, Game, Network, App) + config/config.lua
Client/        client components (Settings, World, Network, Input, Ui, App)
MapEditor/     map editor components (Document, Spawns, AssetCreator, FileDialog, App)
cmake/         game2d_library() helper, LuaJIT/sol2 target, coverage settings
Tests/         unit + integration tests
Lua/           lib/ (script objects), items/ (item attributes), monsters/, events/, scripts/, world/ (spawns, NPCs),
               modules/ (require)
Data/          assets.json (asset manifest), assets/ + items/ (settings, sheets, item/outfit/effect/missile definitions), accounts.txt,
               players/ (runtime, Lua files)
Maps/          town.json, forest.json (map format v1)
Assets/        Tilesets/, Sprites/, Fonts/ (optional .ttf; otherwise a Windows system font is used)
tools/         gen_assets.py, gen_maps.py (regenerate placeholder art and test maps), format.ps1/.sh,
               coverage.ps1/.sh, lib/ (tool detection shared by the scripts)
```

## Components

Every component is a folder with `CMakeLists.txt`, `include/` (public headers) and `src/`; it is declared with
`game2d_library(<target> SOURCES ... PUBLIC ... PRIVATE ...)` (`cmake/Game2DComponents.cmake`). Only the headers
of the libraries a target links are on its include path, so a dependency that is not declared does not compile.
Arrows point to dependencies (transitive ones left out).

| Library | Folder | Depends on | Contents |
|---|---|---|---|
| `game_core` | `Libraries/Core` | - | Position, Thing, logging, data paths, TaskDispatcher |
| `game_serialization` | `Libraries/Serialization` | nlohmann_json | JSON manifest (list of JSON files merged into one) |
| `game_sprite` | `Libraries/Sprite` | - | SpriteDefinition, AnimationTimers |
| `game_item` | `Libraries/Item` | core, sprite | ItemType, Item, Inventory, Equipment |
| `game_map` | `Libraries/Map` | core, item | Tile, Map (chunks), Pathfinding, Viewport, map file format (MapIO) |
| `game_assets` | `Libraries/Assets` | item, sprite, serialization | asset manifest: items, outfits, animation groups |
| `game_network` | `Libraries/Network` | core, Boost.Asio | TCP connection with framing, NetworkMessage |
| `game_protocol` | `Libraries/Protocol` | network, map, item | client/server packets |
| `game_render` | `Libraries/Render` | assets, SFML | sprite atlas (Client, MapEditor) |
| `game_gui` | `Libraries/Gui` | SFML | game-independent GUI toolkit |
| `game_server_config` | `Server/Configuration` | LuaJIT (private) | server settings from `config.lua` |
| `game_server_accounts` | `Server/Accounts` | core | accounts file, password hashing |
| `game_server_item_decay` | `Server/ItemDecay` | core, item | timed item transformations |
| `game_server_game` | `Server/Game` | map, assets, protocol, config, accounts, item decay, LuaJIT (private) | world, creatures, combat, items, saves, Lua scripting |
| `game_server_network` | `Server/Network` | network, protocol, game | TCP listener, client sessions |
| `game_client_settings` | `Client/Settings` | nlohmann_json (private) | client settings file |
| `game_client_world` | `Client/World` | assets, map, protocol | client-side game state built from packets |
| `game_client_network` | `Client/Network` | network | connection to the server |
| `game_client_input` | `Client/Input` | core, SFML::Window | key and mouse bindings |
| `game_client_ui` | `Client/Ui` | gui, client world, client settings | login screen and HUD windows |
| `game_editor_document` | `MapEditor/Document` | map | map document: undo/redo, clipboard, validation |
| `game_editor_spawns` | `MapEditor/Spawns` | core, LuaJIT (private) | monster spawn file |
| `game_editor_asset_creator` | `MapEditor/AssetCreator` | assets, serialization, SFML (private) | Asset Creator model: image import, selection, saving |
| `game_editor_file_dialog` | `MapEditor/FileDialog` | comdlg32 (Windows) | native open-file dialog |

The executables (`Server/App`, `Client/App`, `MapEditor/App`) only hold the application glue (main loop, window,
ImGui panels); everything else is in a library and can be linked by `Tests` or another tool.

## Key design points

* **Code style:** `.clang-format` in the repo root (run clang-format 19 on changed files, `tools/format.ps1`).
  Every `if`/`for`/`while` uses braces (`InsertBraces`); keep functions short and split by responsibility.
* **Draw order:** per floor, ground first; then per tile in (y, x) order: items bottom -> top, creatures on the tile,
  the tile's "top" items. The editor uses the same order (lower floor, current floor, optional upper floor).

* **GUI library (`Libraries/Gui/`, see `Libraries/Gui/README.md`):** widget tree owned by `gui::Gui`; anchors, `Column`
  layout, focus + Tab order, mouse capture, window dragging/raising, HUD scale. `gui.handleEvent(e)` returns
  true when a widget used the event, so the game only sees the rest (no hotkeys while typing). Custom widgets
  derive from `gui::Widget`; `WidgetFactory` builds widget trees (built-in and registered custom types) from
  JSON. Works without a font (headless tests in `Tests/test_gui.cpp`).
* **Client UI components (`Client/Ui/`, one class per file):** `LoginScreen`, `LoginForm`, `Hud` composed of
  `InfoBar`, `StatusWindow`, `InventoryWindow`, `ChatWindow`, `MenuWindow`, `SettingsWindow`; `GameClientHud.cpp`
  only wires them to the game. Gui widgets (`ItemSlot`, `ItemGrid`, ...) also live in one file each.
* **Unbounded world + chunks:** a map is one logical world (x/y over the whole uint16 range, no width/height).
  Tiles live in 32x32 chunks (all floors) loaded on demand from the map file and unloaded after
  `chunkUnloadDelaySeconds` without players nearby; chunks listed in `permanentChunks` (editor: key K) never unload.
  Lua: `Game.setChunkPermanent/isChunkPermanent/isChunkLoaded`.
* **TaskDispatcher (`Libraries/Core/include/Core/TaskDispatcher.h`):** one queue for every timed game task: recurring world
  phases (walks, monsters, NPCs, creature events, spawns/chunks), player auto-attack and health/mana regeneration
  timers, item decay and Lua `addEvent`/`stopEvent`. Monsters attack from their own think cycle, idle
  players have no combat timers armed, and a late tick never causes a burst of catch-up attacks.
* **Items:** stackable items merge up to `maxStack` (default `defaultMaxStack` = 100 in the asset settings); a tile holds
  any number of items/stacks. 20-slot inventory and 8 equipment slots per player (saved in the player file, `starterItems` in
  `config.lua`), moves validated by the server (adjacency for pick-up, range + line of sight for throwing);
  food and potions are Lua actions (`Lua/items/consumables.lua`).
* **Equipment:** slots head, necklace, body, weapon, shield, legs, feet, ring. Where an item is worn and what it adds
  (attack, defense, armor, maxHealth, speed) is set in Lua at startup: `ItemType("leather armor"):register{slot = "body", armor = 3}`
  (`Lua/items/equipment.lua`). Drag items onto the paper doll or right-click them; the status window shows the totals.
* **Mana & spells:** every player has a level-based mana pool (the blue bar in the status window; `PlayerStats`
  also sends mana/maxMana) that regenerates together with health. Spells are Lua objects (samples in
  `Lua/spells/attack.lua`): `Spell("exori vis"):register{level, mana, cooldown, range, area, minDamage, maxDamage,
  effect, missile, message}`. Saying the words in chat casts the spell: level, cooldown, mana and attack target are
  checked, mana is spent and every monster on the area tiles takes damage. An area is a list of `{dx, dy}` offsets
  relative to the caster (`range = 0`) or to the current attack target (`range > 0`).
* **Distance effects:** `DistanceEffect` (from, to, missile type) for ranged monster attacks and Lua
  `Game.sendDistanceEffect`; the client animates the missile frames (from the `missiles` assets) and computes the rotation
  from the flight direction.
* **AI only where it is seen:** monsters and NPCs think only while a player can see them.

* **Tiles:** sparse 32x32 sectors per floor, items sorted by layer
  (ground, border, bottom, common, top) + creatures; floors 0..15 with 7 = surface.
* **Map streaming:** login/teleport sends a full 18x14 description of all visible floors
  (perspective offset per floor, run-length compressed empty tiles); each step sends only
  the new row/column (`MapSlice`); clients drop tiles that left the view.
* **Protocol:** every message is a `NetworkMessage` whose body starts with a `uint32` opcode;
  frames are `[u16 len][u8 flags][u32 adler32][payload]`, large messages are fragmented.
* **Security:** server-authoritative movement, plain-text passwords, generic login errors,
  no concurrent logins, rate limiting, plaintext only on loopback unless `allowInsecureRemote`
  (TLS is the next step before exposing the server publicly).
* **Stairs/holes** move you like a normal step onto the other floor (no teleport); upper floors
  are offset one tile up-left, so stairs-up and the stairs-down above them share a screen spot.
  **Ladders** are used, not stepped on: they always lead one floor up, onto the tile south of the ladder's spot
  (ladder x, y + 1, z - 1; no destination to set in the editor), and move you there at once, without a walk animation.
* **JSON only for assets:** item, outfit, effect and missile definitions (effects, missiles and outfits are referenced
  by name from Lua as `EFFECT_TELEPORT`, `MISSILE_ARROW`, `OUTFIT_KNIGHT`, ...) and maps. Everything else (config,
  monsters, spawns, item attributes, saves) is Lua. `Data/assets.json` is only a manifest; each listed file holds any
  combination of sections (`settings`, `sheets`, `items`, `outfits`, `effects`, `missiles`), none is required, and the
  sections of all files are merged (`Libraries/Assets/include/Assets/Assets.h`; new asset types plug in with `Assets::registerSection`):
  ```text
  Data/assets.json             {"version": 3, "files": ["assets/settings.json", "items/ground.json", ...]}
  Data/assets/settings.json    {"settings": {"tileSize": 32, ...}, "sheets": {"terrain": "Assets/Tilesets/terrain.png", ...}}
  Data/items/ground.json       {"items": [{"id": 7, "name": "water", "kind": "ground", "sprite": {...}}, ...]}
  ```
  Ids (and names of outfits, effects, missiles) must be unique per type across all files; item id 0 is reserved. Unknown
  fields, unknown sheets, decay targets and duplicates are reported with the file names. The map editor saves item
  types back to the file they came from, keeping the other sections of that file (new types: the selected type's file,
  imported tilesets: `items/<sheet>.json`).
* **Sprites:** every element says exactly which rectangles of which sheet it is made of:
  `"sprite": {"sheet": "terrain", "size": 32, "frames": [{"x": 320, "y": 0}, {"x": 352, "y": 0}], "frameMs": 350,
  "isSynchronised": true}`. `size` is in pixels (`32` or `[64, 32]`, default the tile size, at most 4 tiles); a still
  sprite gives `"x"`/`"y"` instead of `frames`; `"frames": 3` is short for three rectangles in a row from `x`/`y`.
  Sprites larger than a tile stand on their tile and extend up/left from it (a creature still occupies one tile).
  Outfits give one sprite per direction (`"directions": {"north": {...}, "east": ..., "south": ..., "west": ...}`,
  `sheet`/`size` once for all); frame 0 is standing, the others are shown while walking.
* **Animation timers:** while loading, looping animations (items, missiles) are grouped by frame count and frame
  duration; each group has one timer (`AnimationTimers`), advanced once per rendered frame, never one per object.
  `isSynchronised: true` (default) shows the group's frame on every instance; `false` gives every instance a random
  start frame (kept across tile updates). Magic effects play once from their first frame.
* **Item decay:** `"decayTime"` (ms) and `"decayTo"` (item id; `0` = the item disappears) on an item type. An instance
  starts decaying when it is placed in the world or given to a player; when the time is up it turns into `decayTo`
  keeping its count, action id, transition and properties (and the new type may decay further). Every decay is one
  task of the game's `TaskDispatcher` (`Server/ItemDecay/include/ItemDecay.h`); a carried item's time left is saved with the
  player (`decay = ms`) and resumes on login. Items placed by the map editor do not decay until they are moved.
  Stackable items cannot decay. Example (`Data/items/corpses.json`): a dead wolf or goblin turns into a pile of bones
  after 30 s (`"decayTime": 30000, "decayTo": 93`), and the bones disappear 30 s later (`"decayTo": 0`).
* **Monsters & combat:** types in `Lua/monsters/` (`MonsterType("Rat"):register{...}`), spawns in `Lua/world/spawns.lua`
  (`Spawn{center, radius, respawn, monsters = {{name, count}, ...}}`, several types per spawn; `spawnMonsters` in
  `config.lua`). Monsters chase their target anywhere; one further than `monsterLeashDistance` from its spawn is
  teleported back. A* pathfinding, melee/ranged attacks, health bars, experience/levels, death penalty,
  corpses, protection zones (tile flag `PZ` in the editor). Lua: `Game.createMonster(name, pos)`,
  `creature:getHealth()/addHealth(n)`, `player:getLevel()/addExperience(n)`, events `kill`, `death`.
* **Art style:** oblique (cavalier) projection: height goes 45° up-left (32 px = one floor), walls are
  boxes with top/south/east faces, objects up to 2x2 tiles (`"size": 64` in their sprite).
  `python tools/gen_assets.py` regenerates the sprite sheets and the asset files (`Data/assets.json`, `Data/assets/`,
  `Data/items/`).
* **Lua:** one global world map. Scripts define objects and register them (`Lua/lib/core.lua`): `CreatureEvent`
  (login/logout for everyone; move, think, healthchange, advance, death, kill per creature via
  `creature:registerEvent(name)`), `GlobalEvent` (startup, shutdown, think), `TalkAction`, `Spell`, `Action` (by item id / action id),
  `MoveEvent` (stepIn), `EventCallback` (onLook, onMoveItem, onEquip, onDeEquip, onTargetCombat, onGainExperience,
  onTransition). Load order: lib, items, monsters, spells, events, scripts, world. Scripts hold creature handles (ids);
  all world changes go through validated `Game` methods. `reload` on the server console reloads everything.

## Known limitations

* No TLS yet: use only locally / on a trusted LAN.
* No client-side walk prediction: the client waits for server confirmation, so high latency
  makes walking feel delayed (no rubber-banding, though).
* No loot tables or PvP yet.

See `PROGRESS.md` for status and next steps.
