# Linux source build (x86-64)

Use your own clean Japanese SLPS-01787 disc. The build prepares both Japanese and English editions. Keep the disc, generated code and build directory private.

## Requirements

- GCC and G++ with C++20 support, CMake 3.22 or newer, Ninja and SDL3 development files (3.2 or newer, including the SDL3 CMake package).
- For CHD only: `chdman` from MAME tools (`mame-tools` on some distributions), `sh`, `mktemp` and `sha256sum`.
- Internet access for the Cabal Translations 1.2.2 patch, or put `english.xdelta` in the repository root before configuring.

No system-wide installation is required. If your tools are in `~/tools/bin`, run `export PATH="$HOME/tools/bin:$PATH"` in the build shell.

## Build

From the repository root, choose one input and replace the example path. For a raw BIN:

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCHD= "-DBIN=$HOME/Discs/Japan.bin"
cmake --build build-linux
```

For a CHD:

```sh
cmake -S . -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCHD=$HOME/Discs/Japan.chd"
cmake --build build-linux
```

`CHD` takes precedence over `BIN`. Clear it with `-DCHD=` when switching back. A `.chd` path passed to `BIN` also works. The build extracts `build-linux/chd/disc.cue` and `disc.bin` together and uses that BIN, ignoring any CUE beside the input. The launcher does not open CHDs directly.

To extract separately, run:

```sh
scripts/chd2bin.sh "$HOME/Discs/Japan.chd" build-linux/chd
```

The second argument defaults to `build-linux/chd`. Use a dedicated directory: successful extraction replaces `disc.cue` and `disc.bin` there. The script checks the BIN against SHA-256 `c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f` before installing the pair and printing both paths.

## Run

```sh
./build-linux/play/LondonRecompiled
```

Keep the entire `play` directory together. Start a game from the launcher. At the title screen press Enter, then Down, then Z. Esc returns to the launcher. F5/F9 save/load the first slot, F6/F10 the backup slot, and F11 toggles fullscreen.

Portable Easy Setup and its installer are Windows-only. Campaign artwork and the F2/F3 speed shortcuts are also guarded by Windows-only code in this version.

## Headless checks

```sh
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./LondonRecompiled --smoke && ./LondonRecompiled --verify
```

These use `play/test-profile` instead of your normal saves. Smoke exercises the SDL launcher, virtual input, settings and a save preview. Verify checks frame hashes, save restoration and deterministic replay in both editions. Dummy drivers do not test physical displays, audio devices or controllers.
