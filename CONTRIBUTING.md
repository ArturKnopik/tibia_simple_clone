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
```

## Code rules

* C++20; follow `.clang-format` (braces on every `if`/`for`/`while`), `.editorconfig` for other files.
* Small functions; split files by responsibility (see `Client/src/ui/`, `Gui/`).
* Every new feature or fix comes with a test in `Tests/` when it can be tested headless.
* Never log or send passwords; never commit real credentials, keys or `Data/players/`.
* Network protocol changes: bump `PROTOCOL_VERSION`.
* Generated files (`Data/items.json` + `Data/items/`, `Maps/*.json`, `Assets/**/*.png`) change only through `tools/gen_*.py`.
