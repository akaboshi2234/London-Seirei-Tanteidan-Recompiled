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
  precedence over the system compiler. `clang++` is preferred when available
  because it compiles the generated module about three times faster than `g++`;
  both editions are compiled at the same time.
- Internet access to download the Cabal Translations 1.2.2 patch with `curl`
  or `wget`, or put `english.xdelta` beside `LondonRecompiled` for offline use.
- About 1 GB of free space for the first setup: the prepared runtime and music take about 488 MB, and peak disk use during setup is about 541 MB.

### Disk space

Measured on a clean Linux setup:

- **Download:** about 5.0 MB (the package includes the full launcher source).
- **Installed after setup:** about 488 MB in `recompdata` — extracted disc image
  (227 MB), generated code and data (241 MB), compiled modules (15 MB) and musical
  library (4.4 MB). Profile and saves are under 1 MB; the extracted launcher folder
  adds about 16 MB.
- **Temporary peak during the first setup:** about 541 MB in total on disk. The
  `setup-*` working folder grows to about 483 MB and is renamed to `runtime-v3` when
  setup succeeds (it is not a second copy); the compiler adds about 58 MB of
  temporary files and the English patch download about 38 MB. Allow about 1 GB free
  for the first run.
- Your original BIN (261 MB) or CHD (about 126 MB) stays in its own folder.

### Build and package

The quickest way on any Linux distribution is the build script, from the
repository root or from the root of the extracted Linux package:

```sh
scripts/build-launcher-linux.sh
# or choose the build folder:
scripts/build-launcher-linux.sh --build build-portable
```

The script checks CMake 3.22+, Ninja, a C++20 compiler (`g++` or `clang++`)
and SDL3 3.2+. If SDL3 is not installed it downloads the verified SDL 3.2.28
source and builds it locally (pass `--no-download` to only show installation
instructions, or `--sdl3-prefix /path/to/SDL3` to use an existing install).
Use `--help` for all options. It configures `LONDON_PORTABLE=ON` and Release
mode, then builds `build-portable/portable/LondonRecompiled`.

The equivalent manual commands are:

```sh
cmake -S . -B build-portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON
cmake --build build-portable
python3 scripts/package-portable-linux.py --build build-portable
```

The packaging script stages `build-portable/London-Recompiled-v0.6.0-Linux-x64/`
and `build-portable/London-Recompiled-v0.6.0-Linux-x64.tar.gz`. To bundle a Linux
Zig directory in the package, add `--zig /path/to/zig-linux-x64`.

The package contains the launcher, UI locales, translations metadata, runtime
C++ sources, licences and the complete launcher development source tree
(`CMakeLists.txt`, `prepare.cpp`, `host.cpp`, `install.cpp`, `src/`, `vendor/`,
`scripts/`). This means a downloaded package can rebuild the launcher without
cloning the repository:

```sh
tar -xzf London-Recompiled-v0.6.0-Linux-x64.tar.gz
cd London-Recompiled-v0.6.0-Linux-x64
scripts/build-launcher-linux.sh --build /tmp/london-build
```

Or manually from the extracted folder:

```sh
cmake -S . -B /tmp/london-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON
cmake --build /tmp/london-build --target LondonRecompiled
```

The package never contains `original.iso`, `generated/`, `*.exe`, `program.inc`,
`disc.json` or compiled `libprogram*.so` modules; the packaging script rejects
them. It also never contains Windows-only `vendor/SDL3/lib` binaries.

### Release packages (maintainers)

Use the `London-Recompiled-Linux-x64` artifact from the **Linux portable
package** workflow for the exact release commit, not a launcher built on your
workstation. Extract the workflow ZIP to get the versioned `.tar.gz`. Pushes to
`main` and `v*` tags produce artifacts without modifying releases.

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

For CHD, setup decodes the image natively (built-in CHD reader, no extra
tools). It rebuilds the BIN in memory, validates it, and skips everything
when the prepared runtime is complete.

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
   modules locally in parallel, writing progress lines and `compile.log` on
   failure.
3. Writes everything derived from the disc into `recompdata/runtime-v3` beside
   the executable, including `original.iso`, `generated/`, the prepared
   executables, `disc.json` and the compiled modules, then adds the `complete`
   marker and starts the launcher.

On a typical PC this first run takes about half a minute with `clang++`
(about 80 s with only `g++`); `docs/SETUP-SPEED.md` has the measured per-phase
timings.

For headless or scripted setup, or to choose the file explicitly:

```sh
./LondonRecompiled --prepare --game "/path/Japan.chd" --data /path/to/data
./LondonRecompiled --play --data /path/to/data
./LondonRecompiled --runtime-check --data /path/to/data
./LondonRecompiled --migrate-runtime --data /path/to/data
```

The data directory defaults to `recompdata` beside the executable and can be
overridden with `--data` or the `RECOMPLAUNCHER_DATA` environment variable. It
also contains `profile/` (saves, autosave, campaign, chapter replay snapshots,
settings, and `memcards/card1.mcd` for in-game memory card saves) and
`profile/test-profile/` for checks. Back up `profile` before moving the
installation and keep all of `recompdata` private. If a build fails,
a `setup-*` folder keeps `compile.log` for diagnosis; to force a rebuild, close
the game and remove `runtime-v3` while keeping `profile`.

### Upgrading and version compatibility

**Your saves and settings are always kept.** Update by replacing the launcher
and its assets (or extracting the new package into a new folder) and keeping
your existing `recompdata/profile` directory. `recompdata/profile/launcher.json`
is versioned (`schema`), and older layouts are migrated automatically; save
files (`*.lstr`) keep their existing signed, versioned ABI and continue to load.

The launcher and the compiled game modules use a versioned ABI:

- Modules export `module_api_version()` (currently API **2**). The original v0.3
  and v0.4 modules did not export it and are treated as legacy API **1**.
- Functions added after the original ABI (`take_game_events`,
  `view_begin`/`view_rgb`, `gameplay_options`, `debug_survival`, pt-BR hooks)
  are optional capabilities: the launcher checks for each export and disables
  only that feature when an older module does not provide it. A legacy module
  still starts, with a small notice on the home page.
- If both modules in `recompdata/runtime-v3` are truly incompatible (different
  machine layout, missing core exports, or a newer module API than this launcher
  supports), the launcher detects it **before opening** and shows a friendly
  warning in Portuguese and English. It explains that saves, profile, settings
  and controls are preserved and offers to rebuild only
  `recompdata/runtime-v3` from the original Japanese BIN or CHD. Nothing else in
  `recompdata` is deleted. If you quit instead, the old runtime is left
  untouched.

The same check is available to scripts and for support:

```sh
./LondonRecompiled --runtime-check --data /path/to/recompdata
./LondonRecompiled --migrate-runtime --data /path/to/recompdata
```

`--runtime-check` prints a JSON result and exits 0 when the runtime is usable
(`compatible` or `legacy`) or 2 when it needs rebuilding. `--migrate-runtime`
removes only an incompatible/incomplete `runtime-v3` and keeps `profile` and
saves; the next normal launch asks for the BIN/CHD again. `--prepare --game
/path/Japan.bin` also migrates automatically. The CI compatibility test builds
stub modules for the legacy, current and incompatible cases and verifies both
`--runtime-check` and `--migrate-runtime` on every change.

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
scripts/test-portable.sh build-portable/London-Recompiled-v0.6.0-Linux-x64 \
  "/path/Japan.bin" /tmp/london-portable-test
scripts/test-portable.sh build-portable/London-Recompiled-v0.6.0-Linux-x64 \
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

The recommended one-command build is the script above
(`scripts/build-launcher-linux.sh --build build-linux`). To configure manually,
from the repository root choose one input and replace the example path. For a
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
import/export cards as `.mcd`/`.mcr`/`.gme`, import single PS1 saves
`.mcs`/`.psv` into the card and export card saves as `.mcs`/`.psv`); a `.bak`
copy of the previous card is kept before importing, formatting or adding a
save; the card lives in `profile/memcards/card1.mcd`
and manual/automatic slots stay independent of it. Smoke checks that split in
en-US and pt-BR, that the host rejects a manual save into slot 0 and the card
labels, card info and a non-destructive export/import round-trip including
GME and per-save `.mcs`/`.psv`, and writes
`generated/ui-saves-pt-BR.bmp`, `generated/ui-saves-manual-pt-BR.bmp`,
`generated/ui-saves-memcard-pt-BR.bmp` and `generated/ui-saves-en-US.bmp`. Verify checks
frame hashes, save restoration and deterministic replay in both editions, plus
the rewind history cap, held-rewind restore, replay after rewind and saving
after a rewind. Dummy drivers do not test physical displays, audio devices or
controllers. The home page shows Retomar when saved progress exists (see
[RESUME.md](RESUME.md)); smoke checks the selection rules and both home states
and writes `generated/ui-home-resume-pt-BR.bmp` and
`generated/ui-home-new-pt-BR.bmp`.

The standalone `tests/memcard.cpp` integration test exercises the memory card
HLE against an isolated `LONDON_TEST_ROOT`: it checks the formatted 128 KiB
image and frame CRCs, writes a two-block save through the BIOS file calls,
verifies the directory chain, free-block capacity, erase/undelete/rename and
reload of the `.mcd` after reconfiguration, and covers the launcher mode
switches, second card and export/format/import with corrupt-image rejection.
