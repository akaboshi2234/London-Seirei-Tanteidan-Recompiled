# Linux (x86-64)

Two Linux builds are available from the same source tree:

- **Portable launcher** (recommended for players): the package contains no game
  files. You open the launcher, choose your own clean Japanese SLPS-01787 BIN or CHD,
  and the launcher prepares and compiles both editions locally into a private
  data directory.
- **Source development build**: CMake reads your BIN or CHD at configure time.
  Keep the disc, generated code and build directory private.

The portable mode uses the same `LONDON_PORTABLE` option as the Windows Easy
Setup build. Both platforms share the installer core in `install.cpp`; only the
file dialog, patcher download and compiler invocation have platform layers.

## Portable launcher

### Requirements

- **Official Linux x86-64 packages starting with v0.4.2:** glibc **2.35 or
  newer** and the standard C++ runtime. SDL3 is linked into the launcher. Check
  your glibc with `getconf GNU_LIBC_VERSION`. If an older download asks for
  `GLIBC_2.43`, use the new package rather than replacing system libraries.
- **Building the launcher yourself:** install SDL3 3.2 or newer with its CMake
  package. A dynamically linked build also needs the SDL3 runtime library.
- To build the game modules on first run: a C++20 compiler (`g++` or `clang++`
  from PATH, or set `CXX`), **or** a Linux Zig binary placed at `tools/zig/zig`
  (with its `lib/` directory) in the executable folder. Bundled Zig takes
  precedence over the system compiler.
- Internet access to download the Cabal Translations 1.2.2 patch with `curl`
  or `wget`, or put `english.xdelta` beside `LondonRecompiled` for offline use.
- About 2 GB of free space for the prepared disc images and compiled modules.

### Build and package

```sh
cmake -S . -B build-portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON
cmake --build build-portable
python3 scripts/package-portable-linux.py --build build-portable
```

The build creates `build-portable/portable/LondonRecompiled` with its assets.
The packaging script stages `build-portable/London-Recompiled-v0.4.1-Linux-x64/`
and `build-portable/London-Recompiled-v0.4.1-Linux-x64.tar.gz`. To bundle a Linux
Zig directory in the package, add `--zig /path/to/zig-linux-x64`.

The package contains only the launcher, UI locales, translations metadata,
runtime C++ sources and licences. It never contains `original.iso`,
`generated/`, `*.exe`, `program.inc`, `disc.json` or compiled `libprogram*.so`
modules; the packaging script rejects them.

### Release packages (maintainers)

Use the `London-Recompiled-Linux-x64` artifact from the **Linux portable
package** workflow for the exact release commit, not a launcher built on your
workstation. Extract the workflow ZIP to get the versioned `.tar.gz`. Pushes to
`linux-port`, `main` and `v*` tags produce artifacts without modifying releases.

The workflow builds the launcher and static SDL3 inside Ubuntu 22.04. It
extracts the archive and rejects a GLIBC requirement above 2.35, missing
libraries or a dependency on system SDL3 before uploading. It also checks that
the launcher rejects an invalid disc. The full `--smoke` and `--verify` tests
need a private disc; run the headless checks below on the unpacked final
package before publishing. If updating translation files, keep the CI binary
unchanged and repeat the checks. To recheck the binary on Linux:

```sh
python3 scripts/check-linux-abi.py /path/to/unpacked-package/LondonRecompiled
```

### First run

```sh
./LondonRecompiled
```

For CHD only, install `chdman` (often `mame-tools`) on PATH or put it in
`tools/chdman` beside the launcher. Set `RECOMPLAUNCHER_CHDMAN` to an executable
path to override both. Setup runs `chdman extractcd` in a temporary directory
under `recompdata`, removes the CUE and BIN after validation, and skips
conversion when the prepared runtime is complete.

Select the original Japanese **SLPS-01787** BIN or CHD. Setup checks the raw BIN (SHA-256
`c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f`,
273,721,056 bytes). A preparation window then shows the current step and an
advancing progress bar while setup runs; keep it open until it finishes. If
setup fails, the window shows a readable message and the `compile.log` path.
The launcher then:

1. Accepts `english.xdelta` beside the executable, or downloads the Cabal
   Translations 1.2.2 patch (SHA-256
   `331a2f5686ad5cfce10dd5c5f2ad4ab718b9a0d3d9719a9e13e4e8af8f617b4d`)
   using `curl`, then `wget`.
2. Runs `prepare()` for the Japanese and English editions and compiles both
   modules locally, writing progress lines and `compile.log` on failure.
3. Writes everything derived from the disc into `recompdata/runtime-v3` beside
   the executable, including `original.iso`, `generated/`, the prepared
   executables, `disc.json` and the compiled modules, then adds the `complete`
   marker and starts the launcher.

For headless or scripted setup, or to choose the file explicitly:

```sh
./LondonRecompiled --prepare --game "/path/Japan.chd" --data /path/to/data
./LondonRecompiled --play --data /path/to/data
```

The data directory defaults to `recompdata` beside the executable and can be
overridden with `--data` or the `RECOMPLAUNCHER_DATA` environment variable. It
also contains `profile/` (saves, autosave, campaign, chapter replay snapshots,
settings, and `memcards/card1.mcd` for in-game memory card saves) and
`profile/test-profile/` for checks. Back up `profile` before moving the
installation and keep all of `recompdata` private. If a build fails,
a `setup-*` folder keeps `compile.log` for diagnosis; to force a rebuild, close
the game and remove `runtime-v3` while keeping `profile`.

Rewind (hold F2 on the keyboard or L2 on a gamepad by default) and 2× speed
(hold F3 or R2) work on Linux and Windows alike, using the same
ten-snapshots-per-second history capped at 60 frames (~235 MiB including wide
frames). Both are remappable for the keyboard and for each gamepad family on
the launcher's Controls page and save per device in `launcher.json`. Rewind
restores complete in-memory machine snapshots and never rolls back files on
disk, so saves are unaffected. Campaign artwork remains guarded by Windows-only
code in this version; autosave, the chapter replay selector and portable data
layout work on both platforms.

### Headless checks

```sh
scripts/test-portable.sh build-portable/London-Recompiled-v0.4.1-Linux-x64 \
  "/path/Japan.bin" /tmp/london-portable-test
scripts/test-portable.sh build-portable/London-Recompiled-v0.4.1-Linux-x64 \
  "/path/Japan.chd"
```

The script uses a disposable data directory, checks that a wrong BIN is
rejected, runs a real setup, verifies the cache marker is reused, then runs
`--smoke` and `--verify` with SDL dummy drivers and confirms the package still
contains no game-derived files.

## Source development build (disc at configure time)

Use your own clean Japanese SLPS-01787 disc. The build prepares both Japanese
and English editions. Keep the disc, generated code and build directory
private.

### Requirements

- GCC and G++ with C++20 support, CMake 3.22 or newer, Ninja and SDL3
  development files (3.2 or newer, including the SDL3 CMake package).
- For CHD only: `chdman` from MAME tools (`mame-tools` on some distributions),
  `sh`, `mktemp` and `sha256sum`.
- Internet access for the Cabal Translations 1.2.2 patch, or put
  `english.xdelta` in the repository root before configuring.

No system-wide installation is required. If your tools are in `~/tools/bin`,
run `export PATH="$HOME/tools/bin:$PATH"` in the build shell.

### Build

From the repository root, choose one input and replace the example path. For a
raw BIN:

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCHD= "-DBIN=$HOME/Discs/Japan.bin"
cmake --build build-linux
```

For a CHD:

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCHD=$HOME/Discs/Japan.chd"
cmake --build build-linux
```

`CHD` takes precedence over `BIN`. Clear it with `-DCHD=` when switching back.
A `.chd` path passed to `BIN` also works. The build extracts
`build-linux/chd/disc.cue` and `disc.bin` together and uses that BIN, ignoring
any CUE beside the input. This build-time extraction is separate from portable setup.

To extract separately, run:

```sh
scripts/chd2bin.sh "$HOME/Discs/Japan.chd" build-linux/chd
```

The second argument defaults to `build-linux/chd`. Use a dedicated directory:
successful extraction replaces `disc.cue` and `disc.bin` there. The script
checks the BIN against SHA-256
`c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f` before
installing the pair and printing both paths.

### Run

```sh
./build-linux/play/LondonRecompiled
```

Keep the entire `play` directory together. Start a game from the launcher. At
the title screen press Enter, then Down, then Z. Esc returns to the launcher.
F5/F9 save/load the first slot, F6/F10 the backup slot, and F11 toggles
fullscreen.

### Headless dev checks

```sh
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./LondonRecompiled --smoke && ./LondonRecompiled --verify
```

These use `play/test-profile` instead of your normal saves. Smoke exercises the
SDL launcher, virtual input, settings and a save preview, including hotplug
device detection, separate keyboard, PlayStation, Xbox and Nintendo control
presets, the default L2/R2 fast-forward and rewind triggers, remapping of both
actions on keyboard and gamepad, and schema 1/2 config migration. The Saved
games page keeps the automatic slot (generated by the game, read-only) apart
from manual slots 1–6; manual saves never overwrite the automatic slot and
the automatic slot can still be loaded. It also manages the PS1 memory card
used by the game's own Save/Load menu (enable/disable, second card, format,
export/import `.mcr`/`.mcd`); the card lives in `profile/memcards/card1.mcd`
and manual/automatic slots stay independent of it. Smoke checks that split in
en-US and pt-BR, that the host rejects a manual save into slot 0 and the card
labels, card info and a non-destructive export/import round-trip, and writes
`generated/ui-saves-pt-BR.bmp`, `generated/ui-saves-manual-pt-BR.bmp`,
`generated/ui-saves-memcard-pt-BR.bmp` and `generated/ui-saves-en-US.bmp`. It
also runs the Guide page in all ten languages (walkthrough, lost items and the
vector London map), checks the guide data and its CJK glyphs and writes the
captures to `generated/ui-guide-*.bmp`; the guide data lives in `docs/guide`
next to the launcher (see [the guide docs](guide/README.md)). Verify checks
frame hashes, save restoration and deterministic replay in both editions, plus
the rewind history cap, held-rewind restore, replay after rewind and saving
after a rewind. Dummy drivers do not test physical displays, audio devices or
controllers.

The standalone `tests/memcard.cpp` integration test exercises the memory card
HLE against an isolated `LONDON_TEST_ROOT`: it checks the formatted 128 KiB
image and frame CRCs, writes a two-block save through the BIOS file calls,
verifies the directory chain, free-block capacity, erase/undelete/rename and
reload of the `.mcd` after reconfiguration, and covers the launcher mode
switches, second card and export/format/import with corrupt-image rejection.
