#!/usr/bin/env bash
# Formats all C++ sources with clang-format (.clang-format in the project root) - counterpart of format.ps1.
#
#   tools/format.sh           # rewrite files in place
#   tools/format.sh --check   # only report files that need formatting (exit code 1), as the CI does
#
# clang-format is taken from $CLANG_FORMAT, PATH (clang-format, clang-format-19) or Visual Studio (Git Bash).
# Exit codes: 0 ok, 1 formatting problems, 2 missing tools.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
# shellcheck source=tools/lib/prerequisites.sh
. "$root/tools/lib/prerequisites.sh"

check=0
case ${1:-} in
    "") ;;
    --check) check=1 ;;
    -h | --help) sed -n '2,8p' "$0"; exit 0 ;;
    *) echo "unknown argument: $1 (see --help)" >&2; exit 1 ;;
esac

exe=$(find_clang_format) || hint_clang_format
assert_prerequisites
version=$("$exe" --version)
echo "clang-format: $exe ($version)"
case $version in
    *"version 19."*) ;;
    *) echo "warning: CI checks with clang-format 19.1.5; other versions may format differently (pip install clang-format==19.1.5)" >&2 ;;
esac

cd "$root"
mapfile -d '' files < <(find shared Server Client MapEditor Gui Tests -type f \( -name '*.cpp' -o -name '*.h' \) -print0)

if [ "$check" = 1 ]; then
    if ! "$exe" --dry-run --Werror --style=file "${files[@]}"; then
        echo "Formatting problems found. Run tools/format.sh to fix them." >&2
        exit 1
    fi
    echo "All ${#files[@]} files are formatted."
else
    "$exe" -i --style=file "${files[@]}"
    echo "Formatted ${#files[@]} files."
fi
