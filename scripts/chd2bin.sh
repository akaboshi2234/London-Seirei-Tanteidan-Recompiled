#!/bin/sh
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    echo "Usage: $0 input.chd [output-directory]" >&2
    exit 2
fi
if ! command -v chdman >/dev/null 2>&1; then
    echo 'Missing chdman: install MAME tools (mame-tools) or add chdman to PATH.' >&2
    exit 1
fi

case $1 in
    /*) input=$1 ;;
    *) input=$PWD/$1 ;;
esac
out=${2:-build-linux/chd}
mkdir -p -- "$out"
cd -- "$out"
tmp=$(mktemp -d ./extract.XXXXXXXX)
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
(
    cd "$tmp"
    chdman extractcd -i "$input" -o disc.cue -ob disc.bin
    echo 'c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f  disc.bin' | sha256sum -c -
)
mv "$tmp/disc.cue" "$tmp/disc.bin" .
printf 'SLPS-01787 SHA-256 verified\nBIN: %s/disc.bin\nCUE: %s/disc.cue\n' "$PWD" "$PWD"
