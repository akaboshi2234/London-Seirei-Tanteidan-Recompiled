# London Seirei Tanteidan Recompiled | Windows x64

Extract the entire ZIP into a short, writable path. Open LondonRecompiled.exe
and select your clean Japanese SLPS-01787 BIN or CHD. A preparation window shows the
current step and progress while setup runs. Keep the window open until setup
finishes. The first run builds both editions locally and can take several
minutes. Subsequent launches use the prepared files. No Python, system compiler
or administrator access is needed.

For CHD only, put MAME's `chdman.exe` in `tools` beside the launcher or on PATH.
`RECOMPLAUNCHER_CHDMAN` overrides both with an explicit executable path.
Setup extracts a temporary CUE/BIN in `recompdata`, checks the raw BIN size
and SHA-256, then removes both files. A complete installation skips conversion.
For scripted setup: `LondonRecompiled.exe --prepare --game "C:\Discs\Japan.chd"`.

Setup downloads only [Cabal Translations v1.2.2](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2).
For offline use, place that patch beside the executable as english.xdelta.
The disc and patch are checked by SHA-256. See [credits](CREDITS.md).
The Brazilian Portuguese translation is experimental and was made with AI:
pick Português (Brasil) in the launcher to try it. It covers about 99% of the
game text (menus, items, skills and battles included); credits and a few small
screens are still in English. The Language page shows the current game-text
coverage and per-category detail read from the installed package.

RecompLauncher Easy Setup uses the same executable and opens the game directly.
Use Escape to return to the menu. Standalone play opens the menu first.
Back up recompdata/profile before moving or updating. Keep all of recompdata
private. Never distribute it. Failed builds show the compile.log path in the
preparation window and can leave setup-* folders with diagnostics in compile.log.
To force a rebuild, close the game and move
runtime-v3 out of recompdata, keeping profile in place.

Includes Zig 0.13.0 for local compilation. See tools/zig/LICENSE and the
notices in tools/zig/lib.

## What's new in v0.5

- **Brazilian Portuguese translation:** experimental, about 99% of the game text (menus, items, skills, battles, pages and dialogues), with a notice in the launcher that it was made with AI.
- **Memory card saves:** the game's own Save/Load menu now writes to a PS1 memory card image in your profile (enable/disable, second card, format, import/export on the Saved games page).
- **Saved games page:** the automatic slot is read-only and manual slots 1–6 are separate.
- **Launcher:** hero and party art on the dial, per-device control layouts, rewind/fast-forward, music player and display presets.
- **Compatibility:** modules from older versions keep working when possible; incompatible generated files are rebuilt automatically with a clear warning while saves and profile stay untouched.

**Upgrading from v0.4.x** — Keep your `recompdata/profile` folder: saves, settings, controls and memory card are preserved. If the generated runtime needs to be rebuilt for this version, the launcher shows a clear warning in Portuguese and English and offers to rebuild only `recompdata/runtime-v3` (your original BIN or CHD is requested again). Game modules from older versions keep working when possible. See `docs/LINUX.md` in the repository for the full compatibility policy.

## Disk space

Measured on a clean Linux setup; Windows prepares the same files.

- **Download:** about 89 MB (Windows ZIP, includes the Zig compiler).
- **Extracted launcher folder:** about 300 MB, mostly the bundled Zig compiler and standard library.
- **Installed after the game is recompiled:** about 488 MB in `recompdata` — extracted disc image (227 MB), generated code and data (241 MB), compiled modules (15 MB) and music library (4.4 MB). Profile and saves stay under 1 MB.
- **Temporary peak during the first setup:** about 541 MB in total on disk. The `setup-*` working folder grows to about 483 MB and is renamed to `runtime-v3` when setup succeeds (not a second copy); the compiler adds about 58 MB of temporary files and the English patch download about 38 MB. Add the extracted launcher folder and allow about 1 GB free for the first run.
- Your original BIN (261 MB) or CHD (about 126 MB) stays where you keep it.

## How this ZIP is built

Windows packages are produced automatically by the **Windows portable package** GitHub Actions workflow (`.github/workflows/windows-package.yml`) on a `windows-latest` runner with MSVC and Ninja. Each run publishes `London-Recompiled-v0.5-Windows-x64.zip` as a workflow artifact and uploads it to the matching GitHub release on `v*` tags or when started manually with `attach_tag` set to the release tag. The package bundles the `translations/pt-BR` files as an experimental option; game files are never included.
