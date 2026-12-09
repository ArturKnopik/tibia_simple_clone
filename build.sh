#!/usr/bin/env bash
# Builds Game2D on Linux/macOS (Server, Client, MapEditor, Tests) - the counterpart of build.ps1.
#
#   ./build.sh                      # = all, Release
#   ./build.sh server client        # several targets at once
#   ./build.sh tests                # build Tests and run them
#   ./build.sh all --test           # build everything and run the tests
#   ./build.sh all --clean --config Debug
#
# Options: --config Release|Debug, --clean, --test, --vcpkg-root <path> (default $VCPKG_ROOT).
# Build directory: build-linux/ (vstudio/ belongs to the Visual Studio build on Windows).
# Exit codes: 0 ok, 1 build/test failure, 2 missing tools.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=tools/lib/prerequisites.sh
. "$root/tools/lib/prerequisites.sh"

config=Release
clean=0
run_tests=0
vcpkg_arg=""
targets=()
while [ $# -gt 0 ]; do
    case $1 in
        all) ;;
        client) targets+=(Client) ;;
        server) targets+=(Server) ;;
        editor) targets+=(MapEditor) ;;
        tests) targets+=(Tests); run_tests=1 ;;
        --config) config=$2; shift ;;
        --clean) clean=1 ;;
        --test) run_tests=1 ;;
        --vcpkg-root) vcpkg_arg=$2; shift ;;
        -h | --help) sed -n '2,12p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1 (see --help)" >&2; exit 1 ;;
    esac
    shift
done
case $config in Release | Debug) ;; *) echo "--config must be Release or Debug" >&2; exit 1 ;; esac

cmake_exe=$(find_cmake) || hint_cmake
cxx=$(find_cxx) || hint_cxx
vcpkg_root=$(find_vcpkg_root "$vcpkg_arg") || hint_vcpkg
check_sfml_system_libs
assert_prerequisites
export VCPKG_ROOT=$vcpkg_root
echo "cmake : $cmake_exe ($("$cmake_exe" --version | head -n1))"
echo "c++   : $cxx"
echo "vcpkg : $vcpkg_root"

build_dir="$root/build-linux"
if [ "$clean" = 1 ] && [ -d "$build_dir" ]; then
    echo "Removing build-linux..."
    rm -rf "$build_dir"
fi

start=$(date +%s)
if [ ! -f "$build_dir/CMakeCache.txt" ]; then
    printf '\n== Configure ==\n'
    generator=()
    if command -v ninja >/dev/null 2>&1; then generator=(-G "Ninja Multi-Config"); fi
    "$cmake_exe" -S "$root" -B "$build_dir" ${generator[@]+"${generator[@]}"} \
        -DCMAKE_TOOLCHAIN_FILE="$vcpkg_root/scripts/buildsystems/vcpkg.cmake" \
        -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE="$config" \
        -DGAME2D_BUILD_CLIENT=ON -DGAME2D_BUILD_EDITOR=ON -DGAME2D_BUILD_TESTS=ON
fi

printf '\n== Build (%s) ==\n' "$config"
build_args=(--build "$build_dir" --config "$config" --parallel)
if [ ${#targets[@]} -gt 0 ]; then build_args+=(--target "${targets[@]}"); fi
"$cmake_exe" "${build_args[@]}"

# Ninja Multi-Config puts binaries in bin/<Config>, single-config generators in bin/
bin="$build_dir/bin/$config"
[ -d "$bin" ] || bin="$build_dir/bin"
printf '\n== Output: %s ==\n' "$bin"
for exe in Server Client MapEditor Tests; do
    if [ -f "$bin/$exe" ]; then echo "  $exe"; else echo "  $exe (not built)"; fi
done

if [ "$run_tests" = 1 ]; then
    printf '\n== Tests ==\n'
    "$bin/Tests" --gtest_brief=1
fi
printf '\nDone in %ss\n' "$(($(date +%s) - start))"
