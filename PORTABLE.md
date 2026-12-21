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
The Brazilian Portuguese translation is incomplete and included as an
experimental option: pick Português (Brasil) in the launcher to try it. The
Language page shows the current game-text coverage and per-category detail
read from the installed package.

RecompLauncher Easy Setup uses the same executable and opens the game directly.
Use Escape to return to the menu. Standalone play opens the menu first.
Back up recompdata/profile before moving or updating. Keep all of recompdata
private. Never distribute it. Failed builds show the compile.log path in the
preparation window and can leave setup-* folders with diagnostics in compile.log.
To force a rebuild, close the game and move
runtime-v3 out of recompdata, keeping profile in place.

Includes Zig 0.13.0 for local compilation. See tools/zig/LICENSE and the
notices in tools/zig/lib.

## What's new in v0.3

- Hold F2 to rewind up to about six seconds or F3 to run at twice normal speed. Release to resume with audio. Rewind uses up to about 235 MiB of RAM and never rolls back files on disk.
- The home screen shows artwork from your latest valid save. Menus show your active party. The launcher reads these images locally from your Japanese disc.
- Open Shortcuts for the key list. Under Settings → Debugging, optional party immortality leaves allies at 1 HP after lethal damage. It is off by default. Disable it for normal play or scripted defeats.

**Upgrading from v0.2** — Back up recompdata/profile and keep it with the new installation. Select your original BIN again to build the updated runtime-v3 modules. Keep your old installation until you have checked your saves. The Brazilian Portuguese game translation remains incomplete; it is included as an experimental option.

## How this ZIP is built

Windows packages are produced automatically by the **Windows portable package** GitHub Actions workflow (`.github/workflows/windows-package.yml`) on a `windows-latest` runner with MSVC and Ninja. Each run publishes `London-Recompiled-v0.3-Windows-x64.zip` as a workflow artifact and uploads it to the matching GitHub release on `v*` tags or when started manually with `attach_tag` set to the release tag. The package bundles the `translations/pt-BR` files of the built commit as an experimental option; game files are never included.

