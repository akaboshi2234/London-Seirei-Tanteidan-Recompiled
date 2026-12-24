#!/usr/bin/env bash
# Deterministic, offline test suite for the launcher update checker.
#
# Covers:
#   - semver parsing/comparison and GitHub release parsing with local JSON
#     fixtures (tests/fixtures/update: newer, equal, older, prerelease,
#     invalid tag, truncated JSON, HTTP 404/403 bodies, release list fallback);
#   - the asynchronous state machine (timeout/error, throwing transport,
#     prompt cancellation, idle state with the toggle OFF);
#   - toggle persistence on disk (default OFF, round trip, corrupted file);
#   - the real Linux transport (dlopen libcurl) against a fake libcurl.so.4
#     that never opens a socket;
#   - the launcher locale strings used by the update UI.
#
# Usage: tests/run_update_tests.sh [--build DIR] [--runs N] [--sanitize]
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build="${TMPDIR:-/tmp}/london-update-tests"
runs=5
sanitize=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --build) build=$2; shift 2 ;;
        --runs) runs=$2; shift 2 ;;
        --sanitize) sanitize=1; shift ;;
        -h|--help) sed -n '2,20p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done

mkdir -p -- "$build"
build=$(cd -- "$build" && pwd)
cd -- "$root"

curl_cflags=""
if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists libcurl 2>/dev/null; then
    curl_cflags=$(pkg-config --cflags libcurl)
fi
common=(-std=gnu++20 -O2 -Wall -Wextra -Wpedantic -Ivendor -I"$root/src/launcher")
if [ "$sanitize" = "1" ]; then
    common+=(-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    echo "== Building with ASan/UBSan =="
else
    echo "== Building deterministic update tests =="
fi

# shellcheck disable=SC2086
g++ "${common[@]}" $curl_cflags tests/update_version.cpp src/launcher/update_check.cpp \
    -o "$build/update_version" -ldl -lpthread
# shellcheck disable=SC2086
g++ "${common[@]}" -shared -fPIC $curl_cflags tests/update_curl_mock.cpp \
    -o "$build/libcurl.so.4"
# shellcheck disable=SC2086
g++ "${common[@]}" $curl_cflags tests/update_curl_test.cpp src/launcher/update_check.cpp \
    -o "$build/update_curl_test" -ldl -lpthread

echo "== Core tests (semver, release parser, fixtures, persistence, state machine) =="
for i in $(seq 1 "$runs"); do
    "$build/update_version" --fixtures "$root/tests/fixtures/update" >/dev/null
    echo "  run $i/$runs: PASS"
done
"$build/update_version" --fixtures "$root/tests/fixtures/update"

echo "== Transport tests with fake libcurl (offline) =="
LD_LIBRARY_PATH="$build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
    "$build/update_curl_test" "$root/tests/fixtures/update"

echo "== Locale strings =="
python3 tests/update_locales.py

echo "All offline update-checker tests passed ($runs core runs)."
