#!/bin/sh
# Smoke-test a staged Linux portable package in a disposable data directory.
# Usage: scripts/test-portable.sh <install-dir> <clean-SLPS-01787.bin|.chd> [work-dir]
set -eu

if [ "$#" -lt 2 ] || [ "$#" -gt 3 ]; then
    echo "Usage: $0 install-dir disc.bin|disc.chd [work-dir]" >&2
    exit 2
fi
install=$(cd -- "$1" && pwd)
disc=$(cd -- "$(dirname -- "$2")" && pwd)/$(basename -- "$2")
if [ "$#" -ge 3 ]; then
    mkdir -p -- "$3"
    work=$(cd -- "$3" && pwd)
else
    work=$(mktemp -d "${TMPDIR:-/tmp}/london-portable-test.XXXXXX")
    trap 'rm -rf -- "$work"' EXIT HUP INT TERM
fi
data="$work/data"
exe="$install/LondonRecompiled"
[ -x "$exe" ] || { echo "Missing executable: $exe" >&2; exit 1; }
[ -f "$disc" ] || { echo "Missing disc: $disc" >&2; exit 1; }
if [ -e "$data/profile" ]; then
    echo "Use a disposable data directory without a player profile: $data" >&2
    exit 1
fi

check_package() {
    if find "$install" \( -name original.iso -o -name disc.iso -o -name disc.json \
        -o -name program.inc -o -name 'libprogram*.so' -o -name '*.exe' \
        -o -name '*.bin' -o -iname '*.chd' -o -name '*.cue' -o -name '*.xdelta' \) -print | grep -q .; then
        echo "Portable package contains game-derived files" >&2
        exit 1
    fi
    if [ -e "$install/generated" ] || [ -e "$install/recompdata" ]; then
        echo "Portable package contains generated or user data" >&2
        exit 1
    fi
}
check_package
[ -s "$install/translations/pt-BR/coverage.json" ] || {
    echo "Missing pt-BR coverage data: translations/pt-BR/coverage.json" >&2
    exit 1
}

mkdir -p -- "$data"
echo "== Rejecting a wrong input =="
if "$exe" --prepare --game "$install/README.md" --data "$data" >"$work/wrong.log" 2>&1; then
    echo "Wrong BIN was accepted" >&2
    exit 1
fi
grep -q '^wrong-input game ' "$work/wrong.log" || {
    echo "Missing wrong-input diagnostic" >&2
    cat "$work/wrong.log" >&2
    exit 1
}

case "$disc" in
    *.[cC][hH][dD])
        echo "== Missing CHD helper =="
        if RECOMPLAUNCHER_CHDMAN="$work/missing" "$exe" --prepare --game "$disc" --data "$data" >"$work/missing.log" 2>&1; then
            exit 1
        fi
        grep -q 'mame-tools' "$work/missing.log" || { cat "$work/missing.log"; exit 1; }
        echo "== Rejecting a broken CHD =="
        cp "$install/README.md" "$work/broken disc.CHD"
        if "$exe" --prepare --game "$work/broken disc.CHD" --data "$data" >"$work/broken.log" 2>&1; then
            exit 1
        fi
        grep -q '^wrong-input game CHD' "$work/broken.log" || { cat "$work/broken.log"; exit 1; }
        ;;
esac
echo "== First setup (prepare both editions and compile modules) =="
"$exe" --prepare --game "$disc" --data "$data" >"$work/setup.log" 2>&1 || {
    cat "$work/setup.log" >&2
    exit 1
}
cat "$work/setup.log"
grep -q '^progress 1 Ready' "$work/setup.log"
for file in "$data/runtime-v3/complete" "$data/runtime-v3/original.iso" \
            "$data/runtime-v3/generated/english/disc.iso" \
            "$data/runtime-v3/generated/program.inc" \
            "$data/runtime-v3/generated/english/program.inc" \
            "$data/runtime-v3/libprogram.so" \
            "$data/runtime-v3/libprogram_en.so"; do
    [ -s "$file" ] || { echo "Missing setup output: $file" >&2; exit 1; }
done
marker="$data/runtime-v3/complete"
before=$(stat -c %Y "$marker")
echo "== Cached setup =="
RECOMPLAUNCHER_CHDMAN="$work/missing" "$exe" --prepare --game "$disc" --data "$data" | tee "$work/cache.log"
[ -z "$(find "$data" \( -name '*.cue' -o -name 'disc.bin' -o -name 'chd-*' \) -print)" ]
grep -q '^progress 1 Ready' "$work/cache.log"
[ "$(stat -c %Y "$marker")" = "$before" ] || { echo "Cache was replaced" >&2; exit 1; }

echo "== Smoke and verify with the portable data directory =="
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
export RECOMPLAUNCHER_DATA="$data"
# Smoke writes generated/ui-*.bmp next to the executable. Keep those captures
# in the disposable workspace, not in the package we check for game data.
trial=$(mktemp -d "$work/launcher.XXXXXX")
cp -R "$install/." "$trial/"
"$trial/LondonRecompiled" --smoke --data "$data"
"$trial/LondonRecompiled" --verify --data "$data"
if [ -e "$data/profile" ]; then
    echo "Unexpected player profile created" >&2
    exit 1
fi
[ -d "$data/test-profile" ] || { echo "Missing isolated test profile" >&2; exit 1; }
check_package
echo "PASS Linux portable setup and checks"
