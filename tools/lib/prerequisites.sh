# shellcheck shell=bash
# Tool detection shared by build.sh and tools/*.sh (source it: . "$(dirname "$0")/tools/lib/prerequisites.sh").
# find_* functions print the tool's path (empty when missing). missing_tool records a missing tool with its
# install hint; assert_prerequisites prints all of them at once and exits with code 2 when any is missing.

GAME2D_MISSING_TOOLS=""

# missing_tool <name> <hint line>...
missing_tool() {
    local name=$1
    shift
    GAME2D_MISSING_TOOLS+="  - ${name}"$'\n'
    local hint
    for hint in "$@"; do
        GAME2D_MISSING_TOOLS+="      ${hint}"$'\n'
    done
}

assert_prerequisites() {
    [ -z "$GAME2D_MISSING_TOOLS" ] && return 0
    printf '\nMissing tools:\n%s\n' "$GAME2D_MISSING_TOOLS" >&2
    case $(uname -s) in
        MINGW* | MSYS* | CYGWIN*) echo "On Windows use the PowerShell scripts instead (build.ps1, tools\\*.ps1)." >&2 ;;
    esac
    exit 2
}

# first_command <name>...: path of the first command found on PATH
first_command() {
    local c
    for c in "$@"; do
        if command -v "$c" >/dev/null 2>&1; then
            command -v "$c"
            return 0
        fi
    done
    return 1
}

find_cmake() { first_command cmake; }

# C++ compiler: $CXX, then g++, then clang++
find_cxx() {
    if [ -n "${CXX:-}" ]; then
        first_command "$CXX"
        return
    fi
    first_command g++ clang++
}

find_vcpkg_root() {
    local dir
    for dir in "${1:-}" "${VCPKG_ROOT:-}" "${VCPKG_INSTALLATION_ROOT:-}"; do
        if [ -n "$dir" ] && [ -f "$dir/scripts/buildsystems/vcpkg.cmake" ]; then
            (cd "$dir" && pwd)
            return 0
        fi
    done
    local exe
    exe=$(first_command vcpkg) || return 1
    dir=$(dirname "$exe")
    [ -f "$dir/scripts/buildsystems/vcpkg.cmake" ] && echo "$dir"
}

# clang-format: $CLANG_FORMAT, then clang-format(-19) on PATH, then the one shipped with Visual Studio (Git Bash)
find_clang_format() {
    if [ -n "${CLANG_FORMAT:-}" ]; then
        first_command "$CLANG_FORMAT"
        return
    fi
    first_command clang-format clang-format-19 && return 0
    local vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" vs p
    if [ -x "$vswhere" ]; then
        while IFS= read -r vs; do
            vs=${vs%$'\r'}
            [ -z "$vs" ] && continue
            p="$(cygpath -u "$vs" 2>/dev/null || echo "$vs")/VC/Tools/Llvm/x64/bin/clang-format.exe"
            if [ -x "$p" ]; then
                echo "$p"
                return 0
            fi
        done < <("$vswhere" -all -products '*' -property installationPath 2>/dev/null)
    fi
    return 1
}

# Package-manager specific install command for Debian/Ubuntu, Fedora, Arch or macOS.
pkg_install_hint() {
    local apt=$1 dnf=$2 pacman=$3 brew=$4
    if command -v apt-get >/dev/null 2>&1; then
        echo "sudo apt install $apt"
    elif command -v dnf >/dev/null 2>&1; then
        echo "sudo dnf install $dnf"
    elif command -v pacman >/dev/null 2>&1; then
        echo "sudo pacman -S $pacman"
    elif command -v brew >/dev/null 2>&1; then
        echo "brew install $brew"
    else
        echo "install '$apt' with your package manager"
    fi
}

hint_cmake() {
    missing_tool cmake "$(pkg_install_hint cmake cmake cmake cmake)" "or: pip install cmake   (vcpkg needs CMake >= 3.25)"
}
hint_cxx() {
    missing_tool "C++20 compiler (g++ >= 11 or clang++ >= 14; or set CXX)" \
        "$(pkg_install_hint 'build-essential g++' 'gcc-c++' 'gcc' 'llvm')"
}
hint_vcpkg() {
    missing_tool "vcpkg (VCPKG_ROOT)" \
        "git clone https://github.com/microsoft/vcpkg ~/vcpkg && ~/vcpkg/bootstrap-vcpkg.sh -disableMetrics" \
        "export VCPKG_ROOT=~/vcpkg   (add it to ~/.bashrc), or pass --vcpkg-root <path>" \
        "vcpkg itself needs: $(pkg_install_hint 'git curl zip unzip tar pkg-config' 'git curl zip unzip tar pkgconf' 'git curl zip unzip tar pkgconf' 'git curl pkg-config')"
}
hint_clang_format() {
    missing_tool clang-format \
        "pip install clang-format==19.1.5   (the version CI uses)" \
        "or: $(pkg_install_hint clang-format-19 clang-tools-extra clang clang-format), or set CLANG_FORMAT=<path>"
}
hint_gcovr() {
    missing_tool "gcovr (coverage reports)" "pip install gcovr   (or: pipx install gcovr)" \
        "or: $(pkg_install_hint gcovr gcovr gcovr gcovr)"
}
# SFML (built by vcpkg) needs the system X11/OpenGL/udev development packages on Linux.
check_sfml_system_libs() {
    [ "$(uname -s)" = Linux ] || return 0
    command -v pkg-config >/dev/null 2>&1 || return 0
    local missing="" lib
    for lib in x11 xrandr xcursor xi libudev gl; do
        pkg-config --exists "$lib" 2>/dev/null || missing+=" $lib"
    done
    [ -z "$missing" ] && return 0
    missing_tool "SFML system libraries (pkg-config:$missing)" \
        "$(pkg_install_hint 'libx11-dev libxrandr-dev libxcursor-dev libxi-dev libudev-dev libgl1-mesa-dev' \
            'libX11-devel libXrandr-devel libXcursor-devel libXi-devel systemd-devel mesa-libGL-devel' \
            'libx11 libxrandr libxcursor libxi systemd-libs mesa' '')"
}
