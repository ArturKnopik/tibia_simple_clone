# Game2D – 2D MMORPG engine (C++20 / SFML 3 / Boost.Asio / LuaJIT)

Three applications sharing one library:

| Target | Directory | What it is |
|---|---|---|
| `Server` | `Server/` | authoritative Boost.Asio TCP server, accounts, world, LuaJIT scripting |
| `Client` | `Client/` | SFML 3 client (rendering, camera, zoom, interpolation, floors) |
| `MapEditor` | `MapEditor/` | SFML 3 + Dear ImGui map editor |
| `game_shared` (static lib) | `shared/` | Position, Item/ItemType, Tile, Map, map format, NetworkMessage, protocol, TCP framing |
| `game_render` (static lib) | `shared/Render` | sprite atlas used by Client and MapEditor |
| `Tests` | `Tests/` | GoogleTest unit + end-to-end tests |

## Requirements (Windows 10/11 x64)

* Visual Studio 2022 with the **Desktop development with C++** workload (includes CMake).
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

Use `build.ps1` (or `build.bat` from cmd). It finds CMake, configures if needed and builds in Release.

```powershell
.\build.ps1                  # all tools (Server, Client, MapEditor, Tests)
.\build.ps1 all
.\build.ps1 server
.\build.ps1 client
.\build.ps1 editor
.\build.ps1 tests            # builds Tests and runs them
.\build.ps1 client editor    # several targets at once
.\build.ps1 all -Test        # everything + run tests
.\build.ps1 all -Clean       # delete vstudio/ and rebuild from scratch
.\build.ps1 all -Config Debug
```

Executables are written to `vstudio\bin\Release\` (or `Debug\`). If PowerShell blocks the script, use
`build.bat` (same arguments) or run `powershell -ExecutionPolicy Bypass -File build.ps1`.

The Visual Studio solution and projects are generated into `vstudio\` — open
`vstudio\Game2D.sln`. The folder is generated — don't edit or commit it.

Manual alternative:

```powershell
cmake --preset windows
cmake --build vstudio --config Release
```

### Linux / macOS

`build.sh` is the bash counterpart of `build.ps1` (gcc or clang, vcpkg, build directory `build-linux/`; Ninja when
installed). Missing tools are reported with `apt` / `dnf` / `pacman` / `brew` / `pip` install hints.

```bash
./build.sh all --test             # options: server client editor tests, --config Debug, --clean, --vcpkg-root <path>
```

## Code coverage

`tools/coverage.ps1` (Windows) and `tools/coverage.sh` (Linux) build `Tests` in Debug with `-DGAME2D_COVERAGE=ON`
in a separate `build-coverage/` directory, run the tests and write a report to `build-coverage/coverage/`:
`html/index.html`, `coverage.xml` (Cobertura), `summary.txt` (line coverage per module: shared, Server, Client,
MapEditor, Gui; tests and third-party code are not counted) and `tests.xml`.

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

1. Start the server (from the project root or `vstudio\bin\Release`; it finds the data root by itself):

   ```powershell
   vstudio\bin\Release\Server.exe
   ```

2. Start one or more clients and log in:

   ```powershell
   vstudio\bin\Release\Client.exe
   ```

3. Map editor:

   ```powershell
   vstudio\bin\Release\MapEditor.exe Maps/town.json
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
(exe, DLLs, `Assets\`, `Data\items.json` + `Data\items\`, `Datassets.json`). Player saves, `accounts.txt` and `config.lua` already in
`deployment\` are kept on redeploy (`-Overwrite` replaces the last two). Other options: `-SkipBuild`, `-Zip`.

### Configuration

`Server/config/config.lua` (plain Lua assignments): bind address/port (default `127.0.0.1:7171`), the world map,
step speed, `monsterLeashDistance` (default 50), starter items, engine effects, idle timeout, login attempt limit. The server refuses non-loopback
clients unless `allowInsecureRemote` is set (there is no TLS yet). Other options:
`Server.exe --config <file> --port <n>`.

### Controls

**Client** (all bindings in `Client/src/InputBindings.cpp`): arrows/WASD walk, Ctrl+arrow turn,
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

**Map editor:** tools B brush, E erase, S select, I inspect, P spawn, F tile flags;
PgUp/PgDn floor, mouse wheel zoom, middle mouse pan, Ctrl+Z/Y undo/redo, Ctrl+C/X/V copy/cut/paste,
Del delete selection, Ctrl+S save. The server loads the map named by `map` in `config.lua`.

## Development workflow

Branches + pull requests to `main`, Conventional Commits, CI on every PR (`.github/workflows/ci.yml`:
clang-format check + Windows build of all apps + tests, test results and binaries as artifacts).
Details in [CONTRIBUTING.md](CONTRIBUTING.md); format code with `.\tools\format.ps1`, enable the
pre-commit format check with `git config core.hooksPath .githooks`.

## Project layout

```text
shared/        common library (Core, Item, Tile, Map, Serialization, Protocol, Network, Render)
Gui/           reusable GUI library on SFML (game_gui), independent of the game - see Gui/README.md
Server/        server (include/, src/, config/config.lua)
Client/        game client
MapEditor/     map editor
Tests/         unit + integration tests
Lua/           lib/ (script objects), items/ (item attributes), monsters/, events/, scripts/, world/ (spawns, NPCs),
               modules/ (require)
Data/          items.json + items/ (item appearance), assets.json (outfits, effects, missiles), accounts.txt,
               players/ (runtime, Lua files)
Maps/          town.json, forest.json (map format v1)
Assets/        Tilesets/, Sprites/, Fonts/ (optional .ttf; otherwise a Windows system font is used)
tools/         gen_assets.py, gen_maps.py (regenerate placeholder art and test maps), format.ps1/.sh,
               coverage.ps1/.sh, lib/ (tool detection shared by the scripts)
```

## Key design points

* **Code style:** `.clang-format` in the repo root (run clang-format 19 from Visual Studio on changed files).
  Every `if`/`for`/`while` uses braces (`InsertBraces`); keep functions short and split by responsibility.
* **Draw order:** per floor, ground first; then per tile in (y, x) order: items bottom -> top, creatures on the tile,
  the tile's "top" items. The editor uses the same order (lower floor, current floor, optional upper floor).

* **GUI library (`Gui/`, see `Gui/README.md`):** widget tree owned by `gui::Gui`; anchors, `Column`
  layout, focus + Tab order, mouse capture, window dragging/raising, HUD scale. `gui.handleEvent(e)` returns
  true when a widget used the event, so the game only sees the rest (no hotkeys while typing). Custom widgets
  derive from `gui::Widget`; `WidgetFactory` builds widget trees (built-in and registered custom types) from
  JSON. Works without a font (headless tests in `Tests/test_gui.cpp`).
* **Client UI components (`Client/src/ui/`, one class per file):** `LoginScreen`, `LoginForm`, `Hud` composed of
  `InfoBar`, `StatusWindow`, `InventoryWindow`, `ChatWindow`, `MenuWindow`, `SettingsWindow`; `GameClientHud.cpp`
  only wires them to the game. Gui widgets (`ItemSlot`, `ItemGrid`, ...) also live in one file each.
* **Unbounded world + chunks:** a map is one logical world (x/y over the whole uint16 range, no width/height).
  Tiles live in 32x32 chunks (all floors) loaded on demand from the map file and unloaded after
  `chunkUnloadDelaySeconds` without players nearby; chunks listed in `permanentChunks` (editor: key K) never unload.
  Lua: `Game.setChunkPermanent/isChunkPermanent/isChunkLoaded`.
* **Scheduler (`shared/Core/Scheduler`):** delayed, cancellable tasks run by the game tick (corpse decay,
  Lua `addEvent`/`stopEvent`).
* **Items:** stackable items merge up to `maxStack` (default `defaultMaxStack` = 100 in `items.json`); a tile holds
  any number of items/stacks. 20-slot inventory and 8 equipment slots per player (saved in the player file, `starterItems` in
  `config.lua`), moves validated by the server (adjacency for pick-up, range + line of sight for throwing);
  food and potions are Lua actions (`Lua/items/consumables.lua`).
* **Equipment:** slots head, necklace, body, weapon, shield, legs, feet, ring. Where an item is worn and what it adds
  (attack, defense, armor, maxHealth, speed) is set in Lua at startup: `ItemType("leather armor"):register{slot = "body", armor = 3}`
  (`Lua/items/equipment.lua`). Drag items onto the paper doll or right-click them; the status window shows the totals.
* **Distance effects:** `DistanceEffect` (from, to, missile type) for ranged monster attacks and Lua
  `Game.sendDistanceEffect`; the client animates the missile frames (from `Data/assets.json`) and computes the rotation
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
* **Stairs/holes/ladders** move you like a normal step onto the other floor (no teleport); upper floors
  are offset one tile up-left, so stairs-up and the stairs-down above them share a screen spot.
* **JSON only for assets:** item appearance (`Data/items.json` + sub-files), outfits/effects/missiles
  (`Data/assets.json`, referenced by name from Lua as `EFFECT_TELEPORT`, `MISSILE_ARROW`, `OUTFIT_KNIGHT`, ...) and maps.
  Everything else (config, monsters, spawns, item attributes, saves) is Lua. A main JSON lists its sub-files:
  ```text
  Data/items.json           {"tileSize": 32, "sheets": {...}, "files": ["items/ground.json", ...]}
  Data/items/ground.json    {"items": [{"id": 1, "name": "grass", "kind": "ground", ...}, ...]}
  ```
  The map editor saves item types back to the file they came from (new types: the selected type's file,
  imported tilesets: `items/<sheet>.json`). Item ids must be unique across files.
* **Monsters & combat:** types in `Lua/monsters/` (`MonsterType("Rat"):register{...}`), spawns in `Lua/world/spawns.lua`
  (`Spawn{center, radius, respawn, monsters = {{name, count}, ...}}`, several types per spawn; `spawnMonsters` in
  `config.lua`). Monsters chase their target anywhere; one further than `monsterLeashDistance` from its spawn is
  teleported back. A* pathfinding, melee/ranged attacks, health bars, experience/levels, death penalty,
  corpses, protection zones (tile flag `PZ` in the editor). Lua: `Game.createMonster(name, pos)`,
  `creature:getHealth()/addHealth(n)`, `player:getLevel()/addExperience(n)`, events `kill`, `death`.
* **Art style:** oblique (cavalier) projection: height goes 45° up-left (32 px = one floor), walls are
  boxes with top/south/east faces, objects up to 2x2 tiles (`width`/`height` in `items.json`).
  `python tools/gen_assets.py` regenerates the sprite sheets and the item files (`Data/items.json` + `Data/items/`).
* **Lua:** one global world map. Scripts define objects and register them (`Lua/lib/core.lua`): `CreatureEvent`
  (login/logout for everyone; move, think, healthchange, advance, death, kill per creature via
  `creature:registerEvent(name)`), `GlobalEvent` (startup, shutdown, think), `TalkAction`, `Action` (by item id / action id),
  `MoveEvent` (stepIn), `EventCallback` (onLook, onMoveItem, onEquip, onDeEquip, onTargetCombat, onGainExperience,
  onTransition). Load order: lib, items, monsters, events, scripts, world. Scripts hold creature handles (ids);
  all world changes go through validated `Game` methods. `reload` on the server console reloads everything.

## Known limitations

* No TLS yet: use only locally / on a trusted LAN.
* No client-side walk prediction: the client waits for server confirmation, so high latency
  makes walking feel delayed (no rubber-banding, though).
* No loot tables, spells or PvP yet.

See `PROGRESS.md` for status and next steps.
