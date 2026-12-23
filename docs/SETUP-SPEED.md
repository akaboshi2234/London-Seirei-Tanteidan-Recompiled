# Faster first setup (module build)

The portable launcher compiles `src/runtime/cpu/program.cpp` twice on first run,
once per edition, because each edition has its own generated `program.inc`
(Japanese 131,944 locations, English 133,297). Before, setup compiled the two
modules one after the other: `g++ -O1` on Linux, or the bundled `zig c++ -O1` on
Windows. That compile was about two minutes on Linux, far more than prepare and
translate together.

Setup now starts both edition compiles at the same time and picks a faster
compiler when one is available. The game behavior is unchanged; the same
deterministic frame checksum is produced by old and new modules.

## Measured on one machine

Hardware: Intel i5-9400F (6 cores), 7 GB RAM, Linux (CachyOS), mechanical HDD;
g++ 16.2.1, clang++ 23.1.7, Zig 0.13.0. Times are wall-clock seconds from the
`progress` lines of `LondonRecompiled --prepare` into a fresh data directory
with the real SLPS-01787 BIN and a local `english.xdelta`.
`tools/dev/time_setup.py` prints this breakdown.

| phase | before (g++ -O1, one at a time) | after (clang++ -O3, both at once) |
| --- | --- | --- |
| check Japanese disc (261 MB SHA-256) | 4.9–5.1 s | 2.2–5.0 s |
| check English patch (39.7 MB SHA-256) | 1.0 s | 0.6–1.3 s |
| prepare Japanese edition | 2.0 s | 2.0–2.1 s |
| translate + prepare English edition | 2.3–2.4 s | 2.4–5.1 s |
| compile Japanese + English modules | 113.5–120.4 s (57–59 + 56–62) | 19.2–22.7 s |
| music library | 0.4–1.5 s | 0.1–2.4 s |
| total `--prepare` | **124.4–132.8 s** (~2.1 min) | **30.8–34.2 s** (~32 s) |

Full setup is about **4× faster** in the normal Linux case. The HDD adds
variance: one run while the machine was busy took 57.6 s, still faster than every
baseline run.

Fallback and other platforms, same machine:

| module compiler | compile both modules | full `--prepare` |
| --- | --- | --- |
| clang++ -O3 (used when `clang++` is on PATH) | 19–23 s | 31–34 s |
| g++ -O1 (fallback when only g++ is installed) | 61–69 s | 81 s |
| bundled Zig 0.13 at `tools/zig/zig` (Linux) | 44–53 s | 62 s |
| g++ -O1, old sequential order (before) | 113–120 s | 124–133 s |

Windows: the ZIP ships Zig 0.13, so Windows always compiles with Zig. The same
source cross-compiled here for `x86_64-windows-gnu` (fresh Zig caches) takes
43.6 s per module, and 48.4 s for both at once versus about 80–90 s one after
another. Windows setup overhead (disc check, download, file copy) is small next
to that; expect the compile wait to be about halved compared with earlier
versions.

### Single-module compiler comparison

One process, one edition, same generated source and flags
(`-std=c++20 -shared -fPIC -Wno-tautological-compare -fvisibility=hidden`):

| compiler and flags | wall | max RSS | module size |
| --- | --- | --- | --- |
| g++ -O1 | 56.6 s | 1.17 GB | 7.9 MB |
| g++ -O0 | 17.4 s | — | 7.9 MB |
| clang++ -O1 | 20.6 s | — | 3.9 MB |
| clang++ -O2 | 17.4 s | 439 MB | 3.9 MB |
| clang++ -O3 | 18.1 s | 439 MB | 4.0 MB |
| Zig 0.13 Linux `-O1 -g0` | 41.0 s | 468 MB | 4.4 MB |
| Zig 0.13 Windows `-O1 -g0` | 43.6 s | 462 MB | 2.7 MB |

Two so-compiled modules in parallel with fresh caches: g++ 61.1 s, clang++ -O3
19.0 s, Zig Linux 44.0 s, Zig Windows 48.4 s. Memory is not a problem for the
parallel step: at most two compilers are alive (about 2.4 GB for g++, 0.9 GB for
clang++ or Zig).

## What changed

`install.cpp`:

- **Parallel compile.** `startCompileEdition()` starts one child per edition and
  `waitCompileEdition()` waits afterwards, instead of running the second only
  when the first finished. On Linux the helper process code is split into
  `startProcess`/`waitProcess` (fork/exec/wait); on Windows both `CreateProcessW`
  handles are kept and the shared log is opened with `FILE_SHARE_WRITE`. If
  starting the second compiler fails, the first child is terminated.
- **Compiler choice on Linux.** `clang++` is tried first, then `g++`, then
  `c++`; `CXX` still overrides. clang++ gets `-O3`, g++ stays on `-O1`. The
  other flags are unchanged (`-shared -fPIC -fvisibility=hidden
  -Wno-tautological-compare -I<generated>`).
- **Bundled Zig.** Adds `-g0` (no debug info) on both platforms: Linux modules
  drop from 7.4 to 4.4 MB, Windows `.pdb` files from 5.4 to 3.0 MB, with no
  effect on the machine code. On Linux it also adds `-Wl,-z,nodelete`: Zig
  0.13 defines `__dso_handle` as a zero symbol in ELF shared libraries, so
  `dlclose()` after `--runtime-check` left dangling `atexit` destructors and the
  launcher crashed on exit. Keeping the module mapped fixes that path.
- **One patch hash.** A local `english.xdelta` is verified once by `readInput()`
  instead of being hashed again after loading.
- **Progress label.** Step 5 now reads "Compiling Japanese and English
  modules..." (`setupStepCompile` in the en-US and pt-BR locales; other locales
  fall back to English) because both editions compile in that step.

`src/launcher/launcher.cpp` maps phase 5 to the new label.

## Equivalence and checks

- **Frame benchmark** (`tools/dev/bench_scenes.cpp`, 12 scenes × English and
  pt-BR): modules built by g++ -O1, clang++ -O2, clang++ -O3 and Zig -O1
  produce identical `ram_sha` and `frame_sha` values in every scene. Pinned 3×
  repeats show clang++ -O3 matches or beats g++ -O1 frame time (pt-BR Equip 3.66
  ms both, field 2.94 vs 3.60 ms, battle 3.42 vs 3.61 ms); clang++ -O2 was
  slower in menus (4.04 ms in pt-BR Equip), so -O3 is used.
- `tests/test_runtime_compat.py --exe build-portable/portable/LondonRecompiled`
  PASS with both g++ and clang++ compiler fixtures.
- `scripts/test-portable.sh` PASS on the extracted Linux tarball with the real
  BIN and with the CHD: fresh setup, cached setup, `--smoke` and `--verify`
  (pt-BR 12,418/12,418 records, 100/100 menus, 131/131 pages, music 27 tracks).
- `tests/test_module_compile.py` PASS against the staged Linux package for
  `x86_64-windows-gnu` and `x86_64-linux-gnu`.
- The Windows portable launcher was cross-compiled and linked with Zig 0.13
  (`-DLONDON_PORTABLE`) to check the Windows branch of `install.cpp` and
  `launcher.cpp` build.

## Evaluated and not used

- **Local compile cache.** `recompdata/runtime-v3` already stores the two
  finished modules; a separate cache would duplicate ~8–15 MB and only help
  when the same disc is prepared again into a fresh data directory. Normal
  launches and setup reruns hit the runtime cache instead.
- **Source splitting / amalgamation.** There is already a single translation
  unit: `program.cpp` includes one 6.4 MB `program.inc`. Parsing is about 3 s of
  the g++ time; almost all of it is optimizing and emitting the large generated
  page functions (`-ftime-report`: ~46 s in callgraph expansion). Splitting
  pages into several translation units would need generator and linker changes
  for a similar result to just using clang++; not worth the churn.
- **-O0.** g++ -O0 compiles in 17 s but would slow the emulated game at
  runtime. The modules stay optimized.
- **Faster hashing.** About 7 s of the remaining ~32 s is SHA-256 verification
  of the BIN, English patch and both prepared images (picosha2 runs at roughly
  90–120 MB/s; this CPU has no SHA-NI). Faster SHA-256 code or hardware support
  could save a few seconds but would touch the integrity checks; left as a
  possible follow-up.
