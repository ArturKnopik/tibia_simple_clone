#!/usr/bin/env bash
# Code coverage of the unit/integration tests (Linux/macOS) - counterpart of tools/coverage.ps1.
# Builds Tests in Debug with GAME2D_COVERAGE=ON (gcc/clang --coverage), runs them and writes a report with gcovr.
#
#   tools/coverage.sh                          # build, test, report
#   tools/coverage.sh --open                   # ... and open the HTML report
#   tools/coverage.sh --filter 'Tile*' --no-build
#   tools/coverage.sh --fail-under 60          # exit 1 when line coverage < 60 %
#
# Options: --filter <gtest filter>, --no-build, --clean, --open, --fail-under <percent>,
#          --out <dir> (default build-coverage/coverage), --vcpkg-root <path> (default $VCPKG_ROOT).
# Output: html/index.html, coverage.xml (Cobertura), summary.txt, tests.xml (GoogleTest).
# Counted sources: shared, Server, Client, MapEditor, Gui. Exit codes: 0 ok, 1 failure, 2 missing tools.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
# shellcheck source=tools/lib/prerequisites.sh
. "$root/tools/lib/prerequisites.sh"

filter=""
no_build=0
clean=0
open_report=0
fail_under=0
out_dir=""
vcpkg_arg=""
while [ $# -gt 0 ]; do
    case $1 in
        --filter) filter=$2; shift ;;
        --no-build) no_build=1 ;;
        --clean) clean=1 ;;
        --open) open_report=1 ;;
        --fail-under) fail_under=$2; shift ;;
        --out) out_dir=$2; shift ;;
        --vcpkg-root) vcpkg_arg=$2; shift ;;
        -h | --help) sed -n '2,13p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1 (see --help)" >&2; exit 1 ;;
    esac
    shift
done

build_dir="$root/build-coverage"
out_dir=${out_dir:-$build_dir/coverage}

cmake_exe=$(find_cmake) || hint_cmake
cxx=$(find_cxx) || hint_cxx
vcpkg_root=$(find_vcpkg_root "$vcpkg_arg") || hint_vcpkg
gcovr_exe=$(first_command gcovr) || hint_gcovr
check_sfml_system_libs
# clang writes gcov data in its own format: gcovr has to read it through `llvm-cov gcov`
gcov_cmd=gcov
if [ -n "$cxx" ] && "$cxx" --version 2>/dev/null | grep -qi clang; then
    if llvm_cov=$(first_command llvm-cov llvm-cov-19 llvm-cov-18 llvm-cov-17); then
        gcov_cmd="$llvm_cov gcov"
    else
        missing_tool "llvm-cov (needed with clang)" "$(pkg_install_hint llvm llvm llvm llvm)"
    fi
elif ! command -v gcov >/dev/null 2>&1; then
    missing_tool gcov "$(pkg_install_hint gcc gcc gcc gcc)   (gcov comes with gcc)"
fi
assert_prerequisites
export VCPKG_ROOT=$vcpkg_root
echo "cmake : $cmake_exe"
echo "c++   : $cxx"
echo "vcpkg : $vcpkg_root"
echo "gcovr : $gcovr_exe (gcov: $gcov_cmd)"

start=$(date +%s)
if [ "$clean" = 1 ] && [ -d "$build_dir" ]; then
    echo "Removing build-coverage..."
    rm -rf "$build_dir"
fi

if [ "$no_build" = 0 ]; then
    if [ ! -f "$build_dir/CMakeCache.txt" ]; then
        printf '\n== Configure (coverage) ==\n'
        generator=()
        if command -v ninja >/dev/null 2>&1; then generator=(-G Ninja); fi
        # Client/editor stay on: Tests links game_client_core, map_editor_core and game_gui
        "$cmake_exe" -S "$root" -B "$build_dir" ${generator[@]+"${generator[@]}"} \
            -DCMAKE_TOOLCHAIN_FILE="$vcpkg_root/scripts/buildsystems/vcpkg.cmake" \
            -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE=Debug -DGAME2D_COVERAGE=ON \
            -DGAME2D_BUILD_CLIENT=ON -DGAME2D_BUILD_EDITOR=ON -DGAME2D_BUILD_TESTS=ON
    fi
    printf '\n== Build Tests (Debug) ==\n'
    "$cmake_exe" --build "$build_dir" --target Tests --parallel
fi

tests_exe="$build_dir/bin/Tests"
[ -x "$tests_exe" ] || { echo "$tests_exe not found; run without --no-build" >&2; exit 1; }

rm -rf "$out_dir"
mkdir -p "$out_dir/html"
# counters from earlier runs would add up
find "$build_dir" -name '*.gcda' -delete

printf '\n== Tests ==\n'
test_args=(--gtest_brief=1 "--gtest_output=xml:$out_dir/tests.xml")
[ -n "$filter" ] && test_args+=("--gtest_filter=$filter")
test_exit=0
(cd "$root" && "$tests_exe" "${test_args[@]}") || test_exit=$?

printf '\n== Coverage report ==\n'
gcovr_args=(--root "$root" --object-directory "$build_dir" --gcov-executable "$gcov_cmd"
    --filter "$root/shared/" --filter "$root/Server/" --filter "$root/Client/"
    --filter "$root/MapEditor/" --filter "$root/Gui/"
    --html-details "$out_dir/html/index.html" --cobertura "$out_dir/coverage.xml"
    --txt "$out_dir/summary.txt" --print-summary)
# gcovr checks the threshold itself: exit code 2 = line coverage too low (the reports are still written)
[ "$fail_under" != 0 ] && gcovr_args+=(--fail-under-line "$fail_under")
gcovr_exit=0
"$gcovr_exe" "${gcovr_args[@]}" || gcovr_exit=$?

# per-module totals, the same table coverage.ps1 prints
python3 - "$out_dir/coverage.xml" "$root" <<'PY' | tee -a "$out_dir/summary.txt" || true
import os, sys, xml.etree.ElementTree as ET
cov, root = sys.argv[1], sys.argv[2]
modules = ['shared', 'Server', 'Client', 'MapEditor', 'Gui']
stats = {m: [0, 0, 0] for m in modules}
tree = ET.parse(cov)
src = (tree.findtext('sources/source') or root)
for cls in tree.iter('class'):
    path = os.path.relpath(os.path.normpath(os.path.join(src, cls.get('filename'))), root)
    m = path.replace('\\', '/').split('/')[0]
    if m not in stats:
        continue
    lines = cls.findall('lines/line')
    stats[m][0] += 1
    stats[m][1] += len(lines)
    stats[m][2] += sum(1 for l in lines if int(l.get('hits', 0)) > 0)
row = lambda n, f, l, c: f"{n:<10} {f:>6} {l:>8} {c:>8} {100.0 * c / l if l else 0:>8.1f} %"
print(f"\n{'Module':<10} {'Files':>6} {'Lines':>8} {'Covered':>8} {'Coverage':>10}\n" + '-' * 48)
for m in modules:
    print(row(m, *stats[m]))
tot = [sum(s[i] for s in stats.values()) for i in range(3)]
print('-' * 48 + '\n' + row('TOTAL', *tot))
PY

echo
echo "HTML report : $out_dir/html/index.html"
echo "Cobertura   : $out_dir/coverage.xml"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    { echo '### Code coverage (lines)'; echo '```'; cat "$out_dir/summary.txt"; echo '```'; } >>"$GITHUB_STEP_SUMMARY"
fi
if [ "$open_report" = 1 ]; then
    xdg-open "$out_dir/html/index.html" 2>/dev/null || open "$out_dir/html/index.html" 2>/dev/null || true
fi

if [ "$test_exit" != 0 ]; then
    echo "error: tests failed ($test_exit)" >&2
    exit 1
fi
if [ "$gcovr_exit" = 2 ] && [ "$fail_under" != 0 ]; then
    echo "error: line coverage is below --fail-under $fail_under %" >&2
    exit 1
elif [ "$gcovr_exit" != 0 ]; then
    echo "error: gcovr failed ($gcovr_exit)" >&2
    exit 1
fi
printf '\nDone in %ss\n' "$(($(date +%s) - start))"
