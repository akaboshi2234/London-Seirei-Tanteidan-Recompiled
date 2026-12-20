# London Seirei Tanteidan Recompiled | Windows x64

Extract the entire ZIP into a short, writable path. Open LondonRecompiled.exe
and select your clean Japanese SLPS-01787 BIN. Keep the console open until
setup finishes. The first run builds both editions locally and can take several
minutes. Subsequent launches use the prepared files. No Python, system compiler
or administrator access is needed.

Setup downloads only [Cabal Translations v1.2.2](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2).
For offline use, place that patch beside the executable as english.xdelta.
The disc and patch are checked by SHA-256. See [credits](CREDITS.md).
The Brazilian Portuguese translation is incomplete and is not included.

RecompLauncher Easy Setup uses the same executable and opens the game directly.
Use Escape to return to the menu. Standalone play opens the menu first.
Back up recompdata/profile before moving or updating. Keep all of recompdata
private. Never distribute it. Failed builds can leave setup-* folders with
diagnostics in compile.log. To force a rebuild, close the game and move
runtime-v2 out of recompdata, keeping profile in place.

Includes Zig 0.13.0 for local compilation. See tools/zig/LICENSE and the
notices in tools/zig/lib.
