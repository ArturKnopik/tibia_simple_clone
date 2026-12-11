# Contributing

## Workflow

1. Branch from `main`: `feature/<short-name>`, `fix/<short-name>`, `refactor/...`, `docs/...`, `ci/...`.
2. Commit in small steps with [Conventional Commits](https://www.conventionalcommits.org/) messages:
   `feat(client): settings window`, `fix(server): stairs floor step`, `refactor(gui): ...`, `test: ...`, `docs: ...`, `ci: ...`.
3. Open a pull request to `main` and fill in the template. CI (`.github/workflows/ci.yml`) must pass:
   * **Format** – `clang-format` 19.1.5 with `.clang-format`,
   * **Build and test** – Windows, Release: Server, Client, MapEditor and all tests.
4. Squash-merge after review; delete the branch.

`main` should be protected in the repository settings: require a pull request, the `Format (clang-format)` and
`Build and test (Windows, Release)` checks and an up-to-date branch; no force pushes.

## Local setup

```powershell
git config core.hooksPath .githooks   # pre-commit format check
.\build.ps1 all -Test                 # build everything and run the tests
.\tools\format.ps1                    # format all C++ files (-Check: only report)
.\tools\coverage.ps1 -Open            # code coverage of the tests (HTML report in build-coverage\coverage\)
```

Linux/macOS: `./build.sh all --test`, `tools/format.sh [--check]`, `tools/coverage.sh [--open]`.

Every script checks its tools first (cmake, MSVC or gcc/clang, vcpkg via `VCPKG_ROOT`, clang-format,
OpenCppCoverage or gcovr). If something is missing it lists all missing tools with an install command
(`winget`/`choco`/`pip` on Windows, `apt`/`dnf`/`pacman`/`brew`/`pip` elsewhere) and exits with code 2.
The detection lives in `tools/lib/Prerequisites.ps1` and `tools/lib/prerequisites.sh`.

Coverage (`tools/coverage.*`) builds `Tests` in Debug with `-DGAME2D_COVERAGE=ON` in `build-coverage/`
(MSVC + OpenCppCoverage on Windows, gcc/clang `--coverage` + gcovr on Linux) and counts `Libraries`, `Server`,
`Client` and `MapEditor`. `-FailUnder <percent>` / `--fail-under <percent>` turns it into a gate.
CI runs it as the **Code coverage** job and uploads the report as the `coverage-report` artifact.

## Code rules

* C++20; follow `.clang-format` (braces on every `if`/`for`/`while`), `.editorconfig` for other files.
* Small functions; split files by responsibility (see `Client/Ui/`, `Libraries/Gui/`).
* New code goes into a component library (`Libraries/`, `Server/<Component>/`, `Client/<Component>/`,
  `MapEditor/<Component>/`: `include/` + `src/`, declared with `game2d_library`); the `App/` folders only hold
  application glue. Declare every dependency the headers need as `PUBLIC`, the rest as `PRIVATE`.
* Every new feature or fix comes with a test in `Tests/` when it can be tested headless.
* Never log or send passwords; never commit real credentials, keys or `Data/players/`.
* Network protocol changes: bump `PROTOCOL_VERSION`.
* Generated files (`Data/assets.json`, `Data/assets/`, `Data/items/`, `Maps/*.json`, `Assets/**/*.png`) change only through `tools/gen_*.py`.
