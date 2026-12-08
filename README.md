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
cmake --build build --config Release
```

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

Player positions and Lua storage are saved to `Data/players/` on logout.

### Deployment

`deploy.bat` (or `.\deploy.ps1`) builds Release and copies everything needed to run into `deployment\`:
`Server\` (exe, DLLs incl. MSVC runtime, `config\server.json`, `Data\`, `Maps\`, `Lua\`) and `Client\`
(exe, DLLs, `Assets\`, `Data\items.json` + `Data\items\`). Player saves, `accounts.txt` and `server.json` already in
`deployment\` are kept on redeploy (`-Overwrite` replaces the last two). Other options: `-SkipBuild`, `-Zip`.

### Configuration

`Server/config/server.json`: bind address/port (default `127.0.0.1:7171`), maps to load,
start map, step speed, idle timeout, login attempt limit. The server refuses non-loopback
clients unless `allowInsecureRemote` is set (there is no TLS yet). Other options:
`Server.exe --config <file> --port <n>`.

### Controls

**Client:** arrows/WASD walk, Ctrl+arrow turn, left click a monster (or Space for the nearest) to attack,
`E` use (ladders, chests, signs), right click on an adjacent tile to use it, Enter chat, F10 settings,
Esc close settings / stop attacking / logout. The map always fills the window (zoom is automatic). Ctrl+V / Shift+Insert pastes text into the login fields and chat (first line only, ASCII).
The HUD windows (Status, Chat, Menu) can be dragged by their title bar; chat history scrolls with the mouse wheel.

**Settings (F10 / Menu -> Settings):** HUD scale, font size, window opacity, show FPS, show names, show health
bars, vertical sync, FPS limit; saved to `Data/client_settings.json` when the window is closed and on exit.
**Debug mode** (`--debug` or `"debug": true` in that file) adds a Debug section and keys: fullscreen (F11),
zoom (mouse wheel, `+`/`-`), tile stack (F2), collision overlay (F3), and a detailed status line.
Chat commands: `!pos`, `!steps`, `!stats`. Options: `--host --port --login --password --autologin --debug`,
automation: `--script ddww --screenshot out.png` (script keys: w/a/s/d walk, c collision, k stack, z zoom out,
o settings; without `--autologin` the screenshot shows the login screen).

**Server console:** `reload` (Lua hot reload), `players`, `broadcast <text>`, `lua <code>`, `quit`.

**Map editor:** tools B brush, E erase, S select, I inspect, P spawn, F tile flags;
PgUp/PgDn floor, mouse wheel zoom, middle mouse pan, Ctrl+Z/Y undo/redo, Ctrl+C/X/V copy/cut/paste,
Del delete selection, Ctrl+S save. A new map must be added to `maps` in `server.json` before the server loads it.

## Development workflow

Branches + pull requests to `main`, Conventional Commits, CI on every PR (`.github/workflows/ci.yml`:
clang-format check + Windows build of all apps + tests, test results and binaries as artifacts).
Details in [CONTRIBUTING.md](CONTRIBUTING.md); format code with `.	oolsormat.ps1`, enable the
pre-commit format check with `git config core.hooksPath .githooks`.

## Project layout

```text
shared/        common library (Core, Item, Tile, Map, Serialization, Protocol, Network, Render)
Gui/           reusable GUI library on SFML (game_gui), independent of the game - see Gui/README.md
Server/        server (include/, src/, config/server.json)
Client/        game client
MapEditor/     map editor
Tests/         unit + integration tests
Lua/           events/, scripts/ (incl. scripts/maps/), modules/
Data/          items.json + items/ (item types), monsters.json + monsters/, spawns.json, accounts.txt,
               players/ (runtime)
Maps/          town.json, forest.json (map format v1)
Assets/        Tilesets/, Sprites/, Fonts/ (optional .ttf; otherwise a Windows system font is used)
tools/         gen_assets.py, gen_maps.py (regenerate placeholder art and test maps)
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
* **Client UI components (`Client/src/ui/`):** `LoginScreen` (+`LoginForm`), `Hud` composed of `InfoBar`,
  `StatusWindow`, `ChatWindow`, `MenuWindow`, `SettingsWindow`; `GameClientHud.cpp` only wires them to the game.

* **Tiles (TFS-like):** sparse 32x32 sectors per floor, items sorted by layer
  (ground, border, bottom, common, top) + creatures; floors 0..15 with 7 = surface.
* **Map streaming:** login/teleport sends a full 18x14 description of all visible floors
  (TFS perspective offset per floor, run-length compressed empty tiles); each step sends only
  the new row/column (`MapSlice`); clients drop tiles that left the view.
* **Protocol:** every message is a `NetworkMessage` whose body starts with a `uint32` opcode;
  frames are `[u16 len][u8 flags][u32 adler32][payload]`, large messages are fragmented.
* **Security:** server-authoritative movement, plain-text passwords, generic login errors,
  no concurrent logins, rate limiting, plaintext only on loopback unless `allowInsecureRemote`
  (TLS is the next step before exposing the server publicly).
* **Stairs/holes/ladders** move you like a normal step onto the other floor (no teleport); upper floors
  are offset one tile up-left, so stairs-up and the stairs-down above them share a screen spot.
* **Data files (items, monsters):** a main JSON lists its sub-files, each sub-file defines one element
  (a single object) or several (an `items` / `monsters` array); paths are relative to the main file:
  ```text
  Data/monsters.json        {"files": ["monsters/rat.json", "monsters/wolf.json"]}
  Data/monsters/rat.json    {"name": "Rat", "health": 20, "corpse": 90}
  Data/items.json           {"tileSize": 32, "sheets": {...}, "files": ["items/ground.json", ...]}
  Data/items/ground.json    {"items": [{"id": 1, "name": "grass", "kind": "ground", ...}, ...]}
  ```
  To add a monster: create `Data/monsters/<name>.json` and list it in `Data/monsters.json`. The map
  editor saves item types back to the file they came from (new types: the selected type's file,
  imported tilesets: `items/<sheet>.json`). Item ids and monster names must be unique across files.
* **Monsters & combat:** types in `Data/monsters/` (listed by `Data/monsters.json`), spawns in `Data/spawns.json` (`spawnMonsters`
  in `server.json`), A* pathfinding, melee/ranged attacks, health bars, experience/levels, death penalty,
  corpses, protection zones (tile flag `PZ` in the editor). Lua: `Game.createMonster(name, map, pos)`,
  `creature:getHealth()/addHealth(n)`, `player:getLevel()/addExperience(n)`, events `kill`, `death`.
* **Art style:** oblique (cavalier) projection: height goes 45° up-left (32 px = one floor), walls are
  boxes with top/south/east faces, objects up to 2x2 tiles (`width`/`height` in `items.json`).
  `python tools/gen_assets.py` regenerates the sprite sheets and the item files (`Data/items.json` + `Data/items/`).
* **Lua:** `Lua/events`, `Lua/scripts`, map scripts in `Lua/scripts/maps`; scripts hold creature
  handles (ids), all world changes go through validated `Game` methods.

## Known limitations

* No TLS yet: use only locally / on a trusted LAN.
* No client-side walk prediction: the client waits for server confirmation, so high latency
  makes walking feel delayed (no rubber-banding, though).
* Items cannot be moved/picked up by players yet; no loot/inventory, no spells, no PvP.

See `PROGRESS.md` for status and next steps.
