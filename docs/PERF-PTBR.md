# pt-BR runtime mode performance (host.cpp)

## Symptom and root cause

In the portable v0.4 build, starting the game with the experimental pt-BR
translation made every frame drastically slower than English (reported on
Windows and confirmed on Linux; both use the same `host.cpp`).

`dispatch("playTick")` calls `patchEnglishDialogue(*game)` on every tick while
pt-BR is active. In v0.4 that function, on every frame:

1. rebuilt and re-uploaded the accent glyph table to the module
   (`ptbr_configure_codes` / `ptbr_configure_glyphs`);
2. scanned the whole 2 MB of guest RAM once per static entry with `memchr`
   (297 entries x 2 MB ≈ 600 MB of scanning per frame), plus the dynamic-name
   templates;
3. decoded the active dialogue block and tried the dynamic-name fallback
   again even when nothing had changed;
4. copied the live patched ranges into a new `vector`, allocated fresh
   `starts`/`lens` vectors and pushed them to the module
   (`ptbr_configure_ranges`) every frame.

Measured on Linux (Release, dummy SDL drivers), the host patching accounted for
~43 ms of every ~47 ms frame in pt-BR.

## What changed (`host.cpp`)

* **Dirty tracking (`Game::ptDirty`)** – the RAM scan only runs after something
  that can bring new script/dialogue data into guest RAM: `Game::read()`
  (disc reads), `resetTracking()` (new game / save load) and rewind. The active
  A2 dialogue block is still checked every frame.
* **Single-pass bucketed scan (`ptScanEnglishBlocks`)** – the static entries are
  indexed by their first two bytes once per scan, RAM is walked once to collect
  candidate positions for the used prefixes, then each candidate is verified
  with the same A2-record/padding checks as before. One-byte patterns keep the
  original `memchr` path.
* **Active-block signature (`ptActiveBlockSignature`)** – FNV hash of the active
  dialogue block (header + text, <= 2048 bytes). The dynamic player-name
  fallback only decodes/builds when that signature changes.
* **Glyph table cache (`ptConfigureRuntimeCodes`)** – reconfigures the module
  only when the module pointer or the 224-byte guest width table at
  `0x134f20` actually changes (reuse static vectors).
* **Range table cache (`ptSyncPatchedRanges`)** – validates patched ranges in
  place (no per-frame `keep` vector), rebuilds `starts`/`lens` in reused static
  vectors and calls `ptbr_configure_ranges` only when the set changed
  (`ptRangesDirty` flag or a dropped range).

`debugReadCalls` (a plain counter) was added for the benchmark diagnostics.

## Benchmark

`tools/dev/bench_ptbr.cpp` drives the opening scene through the same
`dispatch("playTick")` path the launcher uses with a fixed key script (1800
frames; dialogue starts around frame 190, reaching 66 patched dialogue blocks).
It prints per-frame timings, range counts and SHA-256 of guest RAM and of the
last rendered 320x240 frame. `--breakdown` calls the same pipeline steps
directly to time `tick`, `patch`, `view` and `caption` separately.

Hardware: Linux x86_64, 6 cores, Release (`-O3`), `taskset -c 3`,
`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`; module built from the same
`program.cpp` for before/after. Translation package: the 157-record pt-BR
package committed at this revision (297 static entries, 2 dynamic entries).

| run (1800 frames)              | mean ms | p50 ms | p95 ms | host patch total | tick total |
|--------------------------------|--------:|-------:|-------:|-----------------:|-----------:|
| v0.4 pt-BR                     | 46.740  | 48.437 | 55.017 | 77 812 ms        | 6 318 ms   |
| v0.4 English                   | 3.185   | 2.637  | 5.668  | 0.06 ms          | 5 734 ms   |
| fixed pt-BR                    | 3.580   | 2.934  | 5.853  | 14.37 ms         | 6 430 ms   |
| fixed English                  | 3.136   | 2.592  | 5.658  | 0.05 ms          | 5 644 ms   |

Same numbers through `dispatch("playTick")` (default path): v0.4 pt-BR mean
47.030 ms / p50 48.560 ms, fixed pt-BR mean 3.537 ms / p50 3.004 ms (English
mean 3.285 ms / p50 2.708 ms).

* Host patching cost dropped from **~43 ms/frame to ~0.008 ms/frame**
  (77 812 ms -> 14.4 ms total, ~5400x less); only 59 disc reads triggered a
  rescan in the 1800 frames.
* pt-BR frame time went from **46.7 ms to 3.58 ms** mean (13x, ~21 fps ->
  ~280 fps in this synthetic benchmark). The remaining ~0.4 ms/frame over
  English is emulated-game rendering/logic cost for the translated text, not
  host patching (the English `tick` total is unchanged before/after).
* Behaviour is identical: before and after produce the same
  `ram_sha=f232f8f2...e5d1`, `frame_sha=627d9119...2d7` and identical patched
  range counts (1057 frames with patched ranges, max 66 dialogue blocks); the
  English hashes are likewise identical before/after.

### Reproduce

Build the host and modules (`docs/LINUX.md`), then from the repository root:

```sh
export PATH="$HOME/tools/bin:$PATH"
ninja -C build-linux program program_en LondonRecompiled
# benchmark driver (compiled against the same host.cpp + SDL3):
c++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/bench_ptbr.cpp \
    -o build-linux/play/bench_ptbr -lSDL3
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./bench_ptbr en 1800 --breakdown
./bench_ptbr pt 1800 --breakdown
./bench_ptbr pt 1800            # same through dispatch("playTick")
```

`tools/dev/bench_ptbr.cpp` includes `../../host.cpp` with `main` renamed, so it
must be compiled from within the source tree (`tools/dev/` -> repo root) with
`-I vendor`; the binary must sit next to `original.iso`/`generated/` and
`translations/` (the `play` directory) because it uses them like the game does.

## Tests

* `LondonRecompiled --smoke` PASS (with the pt-BR package loaded).
* `LondonRecompiled --verify` PASS (157/157 pt-BR records matched on disc and
  mapped to English; music library, rewind/replay, saves, native restore).
* Benchmark hashes above match the v0.4 baseline byte for byte.

## v0.5.1: pt-BR menu frame time

The v0.5 report "menus slow in pt-BR, e.g. the Equip menu" was not the host
patch cost from v0.4 (that is ~0.01 ms/frame now). Profiling with the menu
driver (`tools/dev/bench_menus.cpp`) showed the remaining cost in the runtime
accent hooks: every accent byte the renderer probes called `ptbrKnownAccent`,
which scanned the whole accent string blob (~340 KB, `memchr` per byte value)
to validate the surrounding characters. Menu screens redraw many accented
item names/help lines every frame, so this dominated the frame in pt-BR while
English never enters the hook.

Changes:

* **`src/runtime/cpu/program.cpp`** – `ptbrKnownAccent` builds a lazy index of
  each accent code's positions in the text blob (`ptbrTextPos`, rebuilt when
  `ptbr_configure_texts`/`ptbr_configure_codes` change the blob). A lookup only
  visits positions of that byte and applies the same surrounding-character
  check. The hook dispatch is otherwise unchanged (hoisting the hook mask or
  switching on PC regressed EN/interpreter code layout ~7%, so it was dropped).
* **`host.cpp`** – the post-read RAM scan is now incremental: a snapshot of the
  2 MB RAM is kept after each scan, only 4 KB chunks whose bytes changed since
  then are rescanned (left-padded by 2064 bytes = largest block record, +16
  ahead), and the static-entry pass uses a third-byte bitmask per prefix bucket
  and only walks buckets that collected candidates. Item tables cache their
  found head addresses and search only the dirty intervals for new copies.
  The snapshot is invalidated by a new `Game`, `resetTracking()` and snapshot
  restore (which set `ptDirty` again).
* **`tools/dev/bench_menus.cpp`** – deterministic menu benchmark driving
  `dispatch("playTick")` from a private test profile (equip/items/status, boot,
  replay chapter 1; `--breakdown` splits tick/patch/view/caption; `-LONDON_PT_PERF=1`
  prints scan/host timers; `--out` writes PPMs).

Measured on the same machine (Linux x86_64, Release `-O3`, `taskset -c 3`, SDL
dummy drivers, 680 measured frames per menu, full pt-BR package):

| scenario (pt-BR) | v0.5 mean ms | fixed mean ms | speedup |
|------------------|-------------:|--------------:|--------:|
| equipar          | 40.31        | 3.17          | 12.7x   |
| itens            | 12.91        | 3.49          | 3.7x    |
| status           | 46.90        | 4.00          | 11.7x   |
| equipar (ch1)    | 2.78         | 2.64          | 1.05x   |
| itens (ch1)      | 2.73         | 2.60          | 1.05x   |
| status (ch1)     | 2.74         | 2.63          | 1.04x   |
| boot             | 2.49         | 2.39          | 1.04x   |

English frames are unchanged or slightly faster (equip 2.86 → 2.76 ms, boot
2.14 → 2.05 ms). Host scan cost per read dropped from 5.5 → 4.7 ms (first/full
scan) and from 31.3 → 7.2 ms (`scanBlocks`) + 4.4 → 2.1 ms (`scanItems`) over
the six rescans of a chapter-replay session. With `LONDON_PTBR_NO_HOOKS=1` the
pt-BR equip frame matches English (2.86 ms), confirming the residual ~0.4 ms
is hook/parse work for translated text, not RAM patching.

Correctness: all 14 scenarios (en/pt × equip/items/status × save/ch1 + boot)
produce identical `ram_sha`, `frame_sha`, `caption_sha` and patched-range
counts before/after; Japanese `ja equip` hashes match too. `--smoke`,
`--verify` (12418/12418 records), `test_script_ui`, `test_skills`,
`test_results` and `test_visible.py` pass.

Reproduce:

```sh
c++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/bench_menus.cpp \
    -o build-linux/play/bench_menus -lSDL3
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
LONDON_PT_PERF=1 LONDON_TEST_ROOT=/path/to/private/profile \
    taskset -c 3 ./bench_menus pt equip --breakdown
```

## Trade-offs and invalidation

* The RAM scan is now event-driven. Any future path that brings script blocks
  into guest RAM without going through `Game::read()`, `resetTracking()` or the
  rewind snapshot must set `ptDirty = true` (and `ptActiveSig = 0`).
* `ptConfigureRuntimeCodes` assumes the pt-BR glyph package is fixed after
  setup (it is loaded once in `loadPortuguese()`); swapping the package at
  runtime would require resetting its cache.
* The dynamic-name fallback still runs once per distinct active dialogue block
  (and once more after patching changes the block hash), not on every frame.
* The range table is still rebuilt on the frames where a disc read added or
  removed a patched block; that happens on 59 of 1800 frames and costs
  microseconds.
* Windows uses the same `host.cpp`; the Windows portable build is compiled by
  the GitHub Actions workflow on push to `linux-port`/`main`.
