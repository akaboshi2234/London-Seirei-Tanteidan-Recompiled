#!/usr/bin/env bash
# Build the Linux portable launcher from a source tree or from the source
# tree shipped inside the Linux portable package.
#
# Usage:
#   scripts/build-launcher-linux.sh [--source DIR] [--build DIR]
#                                   [--sdl3-prefix DIR] [--jobs N]
#                                   [--no-download] [--clean]
#
# The script checks CMake, Ninja, a C++20 compiler and SDL3 3.2+. If SDL3 is
# missing it downloads and builds the verified SDL 3.2.28 release locally,
# unless --no-download is given; in that case clear install instructions are
# printed.
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source_dir=$(cd -- "$script_dir/.." && pwd)
build_dir="$PWD/build-portable"
sdl_prefix=""
jobs=""
allow_download=1
clean=0

usage() {
    cat <<'EOF'
Build the Linux portable launcher (LONDON_PORTABLE=ON, Release, Ninja).

Options:
  --source DIR       project or extracted package root
                     (default: parent folder of this script)
  --build DIR        build directory (default: ./build-portable)
  --sdl3-prefix DIR  SDL3 3.2+ installation prefix (contains lib/cmake/SDL3)
  --jobs N           parallel build jobs (default: CMake/Ninja default)
  --no-download      do not download SDL3 when it is missing; show instructions
  --clean            delete the build directory before configuring
  -h, --help         show this help

Requirements:
  CMake 3.22+, Ninja, g++ or clang++ with C++20, SDL3 3.2+.
  On SteamOS, run this inside a Distrobox/container with your distribution's
  development packages, or let the script build SDL3 locally.
EOF
}

die() {
    echo "Error: $*" >&2
    exit 1
}

need_command() {
    command -v "$1" >/dev/null 2>&1
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --source)
            [ "$#" -ge 2 ] || die "--source needs a directory"
            source_dir=$2
            shift 2
            ;;
        --build)
            [ "$#" -ge 2 ] || die "--build needs a directory"
            build_dir=$2
            shift 2
            ;;
        --sdl3-prefix)
            [ "$#" -ge 2 ] || die "--sdl3-prefix needs a directory"
            sdl_prefix=$2
            shift 2
            ;;
        --jobs|-j)
            [ "$#" -ge 2 ] || die "--jobs needs a number"
            jobs=$2
            shift 2
            ;;
        --no-download)
            allow_download=0
            shift
            ;;
        --clean)
            clean=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            usage >&2
            die "unknown option: $1"
            ;;
    esac
done

if [ "${LONDON_NO_SDL_DOWNLOAD:-0}" = "1" ]; then
    allow_download=0
fi

[ -d "$source_dir" ] || die "source directory not found: $source_dir"
source_dir=$(cd -- "$source_dir" && pwd) || die "cannot enter source directory"
build_dir_parent=$(dirname -- "$build_dir")
mkdir -p -- "$build_dir_parent" || die "cannot create build directory parent: $build_dir_parent"
build_dir_parent=$(cd -- "$build_dir_parent" && pwd) || die "cannot resolve build directory"
build_dir="$build_dir_parent/$(basename -- "$build_dir")"

[ -f "$source_dir/CMakeLists.txt" ] || die "missing $source_dir/CMakeLists.txt (use --source <project root>)"
for required in prepare.cpp host.cpp install.cpp install.h src/launcher/launcher.cpp \
                src/runtime/cpu/program.cpp vendor/imgui/imgui.cpp \
                vendor/SDL3/include/SDL3/SDL.h; do
    [ -f "$source_dir/$required" ] || die "incomplete source tree: missing $required"
done

echo "== Checking build tools =="

need_command cmake || die "CMake is not installed. Install CMake 3.22 or newer (pacman -S cmake, apt install cmake, dnf install cmake, or https://cmake.org/download/)."
cmake_version=$(cmake --version | sed -n '1s/.* \([0-9][0-9]*\)\.\([0-9][0-9]*\).*/\1.\2/p')
[ -n "$cmake_version" ] || die "cannot determine the CMake version"
cmake_major=${cmake_version%%.*}
cmake_minor=${cmake_version#*.}
if [ "$cmake_major" -lt 3 ] || { [ "$cmake_major" -eq 3 ] && [ "$cmake_minor" -lt 22 ]; }; then
    die "CMake $cmake_version is too old; CMake 3.22 or newer is required."
fi
echo "  CMake: $cmake_version"

need_command ninja || die "Ninja is not installed. Install ninja-build (pacman -S ninja, apt install ninja-build, dnf install ninja-build)."
echo "  Ninja: $(ninja --version 2>/dev/null || echo present)"

compiler=${CXX:-}
if [ -z "$compiler" ]; then
    for candidate in g++ clang++ c++; do
        if need_command "$candidate"; then
            compiler=$candidate
            break
        fi
    done
fi
if [ -z "$compiler" ]; then
    die "No C++ compiler found. Install g++ or clang++ (pacman -S gcc, apt install g++, dnf install gcc-c++), or set CXX."
fi
need_command "$compiler" || die "C++ compiler '$compiler' was not found (from CXX or PATH)."
compiler_cmd=$(command -v "$compiler")
probe_file=$(mktemp "${TMPDIR:-/tmp}/london-cxx20.XXXXXX.cpp")
trap 'rm -f -- "$probe_file"' EXIT HUP INT TERM
cat >"$probe_file" <<'EOF'
#include <concepts>
#include <string>
template <std::integral T> constexpr bool ok(T) { return true; }
static_assert(ok(1));
int main() { std::string name = "london"; return name.empty() ? 1 : 0; }
EOF
if ! "$compiler_cmd" -std=c++20 -fsyntax-only "$probe_file" >/dev/null 2>&1; then
    die "$compiler does not support C++20. Install a recent g++ or clang++, or set CXX to a C++20 compiler."
fi
rm -f -- "$probe_file"
trap - EXIT HUP INT TERM
echo "  C++20 compiler: $compiler_cmd"

if [ -n "$sdl_prefix" ]; then
    [ -d "$sdl_prefix" ] || die "SDL3 prefix not found: $sdl_prefix"
    sdl_prefix=$(cd -- "$sdl_prefix" && pwd) || die "cannot enter SDL3 prefix: $sdl_prefix"
fi
if [ -z "$sdl_prefix" ] && [ -n "${SDL3_DIR:-}" ] && [ -d "$SDL3_DIR" ]; then
    echo "  SDL3 CMake package: $SDL3_DIR"
elif [ -n "$sdl_prefix" ]; then
    echo "  SDL3 prefix: $sdl_prefix"
elif need_command pkg-config && pkg-config --exists sdl3 2>/dev/null; then
    sdl_version=$(pkg-config --modversion sdl3 2>/dev/null || echo unknown)
    echo "  SDL3 (pkg-config): $sdl_version"
else
    echo "  SDL3: checking with CMake configure"
fi

if [ "$clean" = "1" ] && [ -d "$build_dir" ]; then
    echo "== Removing old build directory $build_dir =="
    rm -rf -- "$build_dir"
fi

configure() {
    local prefix_arg=()
    if [ -n "$1" ]; then
        prefix_arg=(-DCMAKE_PREFIX_PATH="$1")
    fi
    local compiler_arg=()
    if [ -n "${CXX:-}" ]; then
        compiler_arg=(-DCMAKE_CXX_COMPILER="$compiler_cmd")
    fi
    cmake -S "$source_dir" -B "$build_dir" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON \
        "${prefix_arg[@]}" "${compiler_arg[@]}"
}

configure_log="$build_dir/configure.log"
mkdir -p -- "$build_dir"
echo "== Configuring portable launcher =="
if ! configure "$sdl_prefix" 2>&1 | tee "$configure_log"; then
    sdl_missing=0
    if grep -qi 'SDL3' "$configure_log"; then
        sdl_missing=1
    fi
    if [ "$sdl_missing" = "0" ] || [ "$allow_download" = "0" ]; then
        echo >&2
        echo "CMake configuration failed. Review the messages above." >&2
        if [ "$sdl_missing" = "1" ]; then
            echo "SDL3 3.2+ development files were not found." >&2
            echo "Install SDL3 development files or pass --sdl3-prefix <prefix>:" >&2
            echo "  Arch/CachyOS: sudo pacman -S sdl3" >&2
            echo "  Fedora/SteamOS Distrobox: sudo dnf install SDL3-devel" >&2
            echo "  Ubuntu 24.04+/Debian: sudo apt install libsdl3-dev" >&2
            echo "  Or run without --no-download to build SDL 3.2.28 locally." >&2
        fi
        exit 1
    fi

    echo "== SDL3 3.2+ not found; downloading and building SDL 3.2.28 locally =="
    sdl_deps="$build_dir/_deps"
    sdl_src="$sdl_deps/SDL-release-3.2.28"
    sdl_build="$sdl_deps/sdl3-build"
    sdl_install="$sdl_deps/sdl3-install"
    sdl_zip="$sdl_deps/SDL-release-3.2.28.zip"
    sdl_expected="a221b497324a2e6fe0543f55fde00e241f3e3f500e4a75c01d441a117911b89d"
    mkdir -p -- "$sdl_deps"
    if [ ! -d "$sdl_src" ]; then
        rm -f -- "$sdl_zip"
        if need_command curl; then
            curl -fL --retry 3 --connect-timeout 20 -o "$sdl_zip" \
                "https://codeload.github.com/libsdl-org/SDL/zip/refs/tags/release-3.2.28" \
                || die "Could not download SDL3. Install SDL3 development files with your package manager or pass --sdl3-prefix."
        elif need_command wget; then
            wget -q -O "$sdl_zip" \
                "https://codeload.github.com/libsdl-org/SDL/zip/refs/tags/release-3.2.28" \
                || die "Could not download SDL3. Install SDL3 development files with your package manager or pass --sdl3-prefix."
        else
            die "curl or wget is required to download SDL3; install SDL3 development files manually or pass --sdl3-prefix."
        fi
        if need_command sha256sum; then
            echo "$sdl_expected  $sdl_zip" | sha256sum -c - >/dev/null \
                || die "Downloaded SDL3 archive failed its SHA-256 check."
        fi
        if need_command unzip; then
            unzip -q "$sdl_zip" -d "$sdl_deps"
        elif need_command python3; then
            python3 -m zipfile -e "$sdl_zip" "$sdl_deps"
        else
            die "unzip or python3 is required to extract the SDL3 archive."
        fi
        [ -d "$sdl_src" ] || die "SDL3 archive did not contain $sdl_src"
    fi

    echo "  Building static SDL3 in $sdl_build"
    if ! cmake -S "$sdl_src" -B "$sdl_build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_INSTALL_PREFIX="$sdl_install" -DSDL_SHARED=OFF -DSDL_STATIC=ON \
            -DSDL_TEST_LIBRARY=OFF; then
        echo "Could not configure SDL3. Install the distribution SDL3 development package instead:" >&2
        echo "  Arch/CachyOS: sudo pacman -S sdl3" >&2
        echo "  Fedora: sudo dnf install SDL3-devel" >&2
        echo "  Ubuntu/Debian: sudo apt install libsdl3-dev" >&2
        echo "(plus the X11/Wayland/audio development headers SDL3 needs), or pass --sdl3-prefix." >&2
        exit 1
    fi
    if [ -n "$jobs" ]; then
        if ! cmake --build "$sdl_build" --parallel "$jobs"; then
            die "Building SDL3 failed. Install SDL3 development files with your package manager or pass --sdl3-prefix."
        fi
    elif ! cmake --build "$sdl_build"; then
        die "Building SDL3 failed. Install SDL3 development files with your package manager or pass --sdl3-prefix."
    fi
    cmake --install "$sdl_build" >/dev/null || die "Installing the locally built SDL3 failed."
    sdl_prefix="$sdl_install"
    echo "== Re-running CMake configure with local SDL3 =="
    if ! configure "$sdl_prefix" 2>&1 | tee "$configure_log"; then
        echo "CMake configuration still failed. Review the messages above." >&2
        exit 1
    fi
fi

echo "== Building portable launcher =="
if [ -n "$jobs" ]; then
    cmake --build "$build_dir" --parallel "$jobs"
else
    cmake --build "$build_dir"
fi

exe="$build_dir/portable/LondonRecompiled"
[ -x "$exe" ] || die "Build finished but $exe was not produced."
echo
echo "Built: $exe"
echo "Run it from its folder: $exe"
echo "Optional package archive: python3 scripts/package-portable-linux.py --build \"$build_dir\""
