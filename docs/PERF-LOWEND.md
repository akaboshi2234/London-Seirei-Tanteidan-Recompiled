# Low-end PC performance (frame time, CPU and audio)

Goal: reduce real per-frame CPU cost on weak PCs without changing emulated
timing, saves, rewind, memory card behaviour or rendered pixels. All three
editions (English, pt-BR, Japanese) are covered; the work lowers the host +
recompiled-module cost, so it stacks with the earlier pt-BR host fixes in
`docs/PERF-PTBR.md`.

Baseline: commit `99f2a44` (v0.5.1 + faster setup), modules built from the same
generated `program.inc` with `clang++ 23.1.7 -O3` (the Linux portable setup
preference) or `g++ 16.2.1 -O1` (fallback / Windows-style build).

## Benchmark method (reproducible)

* Host: Linux x86_64, Intel i5-9400F (6 cores, 2.90 GHz), 7.7 GB RAM.
* `tools/dev/bench_scenes.cpp` drives the real `dispatch("playTick")` path for
  13 deterministic scenes (`title`, `opening`, `field_fresh`, `field`,
  `dialogue`, `equip`, `items`, `status`, `battle`, `shop`, `save`, `load`,
  `transition`) in EN / pt-BR / JA (39 runs), with a warmed private profile
  copied per run (`cp -a --reflink=auto`).
* `taskset -c 3`, `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`, Release host
  (`-O3`). Every run prints mean/p50/p95/p99/max frame ms and SHA-256 of guest
  RAM, the last 320×240 frame and rendered captions.
* `tools/dev/profile_module.cpp` samples RIP at 2 kHz while driving the same
  scenes; `tools/dev/profile_lines.py` aggregates the dump with `addr2line`
  against a `-g` build of the module. Field scene is used for the profile
  table below (300/600 measured frames after warm-up).
* `tools/dev/probe_input_lag.cpp` drives the real launcher `App::frame` loop
  headless for the end-to-end pipeline check.

Reproduce the frame matrix (from `build-linux/play`, with a warmed profile
copy in `$root` for each run):

```sh
c++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/bench_scenes.cpp \
    -o build-linux/play/bench_scenes -lSDL3
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
LONDON_TEST_ROOT="$root" taskset -c 3 ./bench_scenes pt field --breakdown
```

Reproduce the module profile (build a debug module in the play folder):

```sh
clang++ -std=c++20 -O3 -g -shared -fPIC -Wno-tautological-compare \
    -fvisibility=hidden -I build-linux/private/generated \
    src/runtime/cpu/program.cpp -o build-linux/play/libprogram.so
g++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/profile_module.cpp \
    -o build-linux/play/profile_module -lSDL3 -ldl
cd build-linux/play
LONDON_TEST_ROOT="$root" taskset -c 3 ./profile_module pt field 600 profile.samples
python3 ../../tools/dev/profile_lines.py profile.samples "$PWD/libprogram.so" 20
```

## Where the frame went (profile)

Samples are from the field scene; `ms` is share of the sampled frame time
(debug module mean: 2.93 ms before, 1.65 ms after; the "after" shares are the
average of three 2 kHz runs, sampling noise about ±1 point).

| work | before | after | change |
|------|-------:|------:|-------:|
| `Machine::run()` loop/bookkeeping | 26.1% / 0.76 ms | 37.6% / 0.62 ms | -18% |
| `Machine::triangle` software rasteriser | 24.7% / 0.72 ms | 7.0% / 0.12 ms | -84% |
| generated `page*()` code + `step()` | 23.3% / 0.68 ms | 29.8% / 0.49 ms | -28% |
| `Machine::read()` | 11.6% / 0.34 ms | 5.9% / 0.10 ms | -71% |
| `Machine::store()` | 2.6% / 0.08 ms | 4.0% / 0.07 ms | -14% |
| `Machine::gp0()` (CPU→VRAM, fills) | 5.8% / 0.17 ms | 6.6% / 0.11 ms | -35% |
| `rgb()` VRAM→RGB24 copy | 1.0% / 0.054 ms (direct) | 2.6% / 0.054 ms | unchanged |
| SPU `mix()` | 0.6% / 0.018 ms | ~0 / ~0 silent-field (0.028 ms battle) | -33..100% |
| libc `memcpy` (rewind history snapshots etc.) | 2.7% / ~0.08 ms | 5.0% / ~0.08 ms | unchanged |

(Store, `gp0` and `memcpy` keep their milliseconds; their share rises because
the whole frame got shorter.)

The field scene spends about a quarter of frame time in the software
triangle rasteriser and 12% in `read()` at baseline; those two, plus the
per-instruction `run()` dispatch checks and the GP0 pixel path, were the
targets below.

## What changed

### `src/runtime/gpu/commands.inc`

* **Triangle rasteriser.** The old loop re-evaluated three edge functions
  (six multiplies) and five divisions per covered pixel. Now:
  * the bbox/scan box is intersected with the drawing clip once; all pixels
    outside the clip were previously tested and rejected by `paint()`;
  * edge functions are linear, so each row gets exact x bounds by solving the
    three edge inequalities (`floorDivPos`/`ceilDivPos`) once per row, then
    the loop only visits pixels inside the triangle;
  * barycentric `u`, `v` and gouraud RGB use a fixed-divisor magic
    reciprocal (`fastDiv`, exact for numerators < 2^34) to start a row and a
    quotient/remainder stepper (`TriLinear`) per pixel — no divisions in the
    pixel loop; `u`/`v` keep the original `area/2` rounding term and RGB
    shading keeps the original floor (no bias);
  * vertices/edge values step by additions; UV/colour shading, texture
    format/CLUT base, blend mode and vertex components are hoisted and the
    loop is templated on `textured`, `gouraud`, `unmodulated` and blend mode;
    texture fetch and `paint()` clip/blend logic are inlined with the original
    integer arithmetic.
  * The reciprocal bound covers the PS1 coordinate range (vertices are
    11-bit signed + 11-bit origin offset; area ≤ ~3.35e7, numerator
    ≤ 255.5 × area < 2^34). Output is byte-identical on every covered pixel,
    including top-left fill rules and all four blend modes.
* **CPU→VRAM stream (`gp0` `pixels`).** Each 16-bit word carries two pixels;
  the old code did two `index/width` divisions per call. Now one division
  gives row/column for the word and the loop steps column/row with wrap.
* **Untextured fills.** `op == 0x02` fills wrapped contiguous row spans;
  solid `0x60..0x63` fills intersect the clip once and write direct rows (0x62
  hoists the blend mode; blend math is identical). Textured `0x64..0x67`
  rectangles keep the existing `texel`/`paint` path.

### `src/runtime/cpu/program.cpp`

* **Rare-PC dispatch in `Machine::run()`.** The per-instruction handler had
  two PC switches (SDK patch attempts, host callbacks), the pt-BR hook PCs,
  the stop PC, game-event PCs, service path, IRQ condition and the
  XP/encounter checks — roughly 30 compares/branches every guest instruction.
  A 1 KB page mask (`(pc>>10)&1023`) marks pages containing those PCs (or the
  current stop PC); the mask is copied per `run()` call so the stop page can
  be added without mutating shared state. Only those pages take the slow path
  with the exact original check order; all other instructions execute just
  `after=next+4`, the IRQ check and `step()`. XP/encounter comparisons only
  run when enabled and on a special page. The IRQ test was reordered to test
  `dicr & 0x12000000` first (equivalent boolean condition, fewer loads when
  idle).
* **`read()` / `store()` fast paths.** Memory-mapped register switches are
  now gated to physical `0x1f8xxxxx`; normal aligned KUSEG/KSEG0/KSEG1 RAM
  mirrors load/store straight from `ram[]` (1/2/4 bytes) without the switch or
  `map()`. Scratchpad, DMA, SPU/DMA registers, unaligned faults and the
  `debugSurvival` combatant-record rewrite stay on the generic path with the
  original semantics.

### `src/runtime/spu/mixer.inc`

* **SPU mix()** hoists per-call constants (ADSR lo/hi, L/R voice volumes,
  pitch, master volume), iterates only the active voice list, and writes the
  current-level register once per voice at the end of the mix instead of once
  per 44.1 kHz sample. Guest code never runs during a mix, so this is exact;
  PCM bytes and the full `Machine` image hash were compared byte-for-byte
  between old and new modules on field (silent) and battle (active voices)
  scenes.

### Profiling tools added

* `tools/dev/profile_module.cpp` – deterministic scene driver + 2 kHz SIGPROF
  sampler (module dump format for `dladdr` offsets).
* `tools/dev/profile_lines.py` – aggregates a dump by function/source line
  with `addr2line`.
* `tools/dev/test_gpu_commands.cpp` – differential fuzz of the optimized GPU
  commands against the pre-optimization reference kept in
  `tools/dev/gpu_commands_reference.inc`.

## Results

### Frame time (pt-BR, 13 scenes, measured windows from `bench_scenes`)

| scene | before mean / p95 ms | after mean / p95 ms | speedup |
|-------|----------------------|---------------------|--------:|
| title        | 2.492 / 2.96 | 2.205 / 2.53 | 1.13× |
| opening      | 2.752 / 4.15 | 2.155 / 2.54 | 1.28× |
| field_fresh  | 3.404 / 4.87 | 2.078 / 2.33 | 1.64× |
| field        | 2.931 / 4.67 | 1.573 / 2.00 | 1.86× |
| dialogue     | 2.804 / 4.26 | 1.536 / 1.97 | 1.83× |
| equip        | 3.659 / 5.70 | 2.108 / 2.33 | 1.74× |
| items        | 3.673 / 5.76 | 2.110 / 2.33 | 1.74× |
| status       | 3.652 / 5.69 | 2.109 / 2.35 | 1.73× |
| battle       | 3.310 / 4.75 | 2.224 / 2.59 | 1.49× |
| shop         | 3.012 / 4.07 | 2.025 / 2.17 | 1.49× |
| save         | 3.312 / 4.36 | 2.222 / 2.61 | 1.49× |
| load         | 3.208 / 4.40 | 2.097 / 2.26 | 1.53× |
| transition   | 2.728 / 4.12 | 1.504 / 1.89 | 1.81× |

Totals: 39 runs, all `ram_sha`, `frame_sha` and `caption_sha` identical
before/after. Mean frame time across the 13 scenes: EN 2.81 → 1.72 ms
(1.64×), pt-BR 3.15 → 2.00 ms (1.58×), JA 2.79 → 1.68 ms (1.66×). Median
speedup 1.64×, range 1.13× (title, mostly fixed cost) to 1.86× (field).
Synthetic headless FPS (`1000/mean`): pt-BR field 341 → 636, equip 273 → 474,
battle 302 → 450, title 401 → 453. Re-running the 39-run matrix on the final
modules reproduced the same hashes and timings within ~1%.

### Build without clang (g++ 16.2.1 `-O1`, Windows-style fallback flags)

Single runs, same roots/hashes (identical):

| scene | before | after | speedup |
|-------|-------:|------:|--------:|
| field (mean; p50 3.71→2.27) | 3.681 ms | 2.161 ms | 1.70× |
| equip (mean 3.773→2.500; p50 2.55→2.41) | 3.773 ms | 2.500 ms | 1.51× |
| battle (p50 3.87→2.47; mean incl. fade warp) | 5.052 ms | 3.876 ms | 1.57× p50; warp 192→127 ms |

`clang++ -O3` module compile: 18.1 → 19.0 s per module (+5%), module file
3.98 → 4.04 MB (+54 KiB). `g++ -O1`: 52–54 s per module here.

### End-to-end launcher loop (probe_input_lag, dummy video, profile autosave)

Command: `LONDON_TEST_ROOT=<profile copy> PROBE_EDITION=pt-BR PROBE_SCENE=auto
PROBE_FRAMES=240 taskset -c 3 ./probe_input_lag --smoke`.

| metric | before | after |
|--------|-------:|------:|
| `App::frame` tick mean / p95 | 3.484 / 5.566 ms | 2.380 / 3.382 ms |
| press→present mean | 14.32 ms | 13.25 ms |
| uniform press→display mean | 20.35 ms | 18.31 ms |
| loop period | 16.665 ms | 16.665 ms |

The launcher still holds its fixed 60 Hz grid (same frame count and timing).
`App::frame` includes the module tick plus `SDL_UpdateTexture` /
`SDL_RenderTexture` / ImGui submission; the software renderer's
`SDL_RenderPresent` spends most of its time waiting for vsync (CPU work of a
1040×720 software present is ~0.65 ms without vsync, and `rgb()` conversion is
0.054 ms).

## Tests

With the final modules in `build-linux/play` (the g++ `-O1` tree build;
the same sources were also built with `clang++ -O3` for the benchmark):

* `./LondonRecompiled --smoke` exit 0, 28 PASS (original Japanese disc).
* `./LondonRecompiled --verify` exit 0, 10 PASS: 12418/12418 pt-BR records
  matched on disc and mapped to English, 131/131 page records, 27 music
  tracks, rewind/replay/PCM/speed-cap/saves/native-restore checks for both
  editions.
* `tests/save_progress.cpp` 15 PASS; `tests/memcard.cpp` 7 PASS.
* `tools/dev/test_script_ui.cpp` PASS (12398/12398 static entries staged in
  RAM); `test_skills.cpp` 794 slots / 1484 total / 0 failures;
  `test_results.cpp` 0 failures; `test_battle.cpp` exit 0.
* `test_visible.py` 8 tests OK; `test_publish_coverage.py` 5 tests OK;
  `publish_coverage.py --check` up to date.
* 39/39 deterministic scene runs byte-identical (RAM/frame/caption hashes);
  `g++ -O1` field/equip/battle runs also hash-identical to the old module.
* `tools/dev/test_gpu_commands.cpp` (differential fuzz of the new
  `commands.inc` against the v0.5.1 reference in
  `tools/dev/gpu_commands_reference.inc`): 0 pixel/state differences in
  19 raster categories × 100 random scenes and 100 full-clip scenes, covering
  all triangle/texture/gouraud/unmod/blend combinations, textured and
  fixed-size rectangles, 0x02 and 0x60-0x63 fills, lines, VRAM copy and
  CPU→VRAM upload with random clip, offset, texture page and blend mode and
  coordinates on screen, at the wrap edges and across the full PS1 range.
* Audio exactness: PCM hash and full `Machine` hash identical old/new mixer
  on field and battle.

## Trade-offs and limits

* `run()` copies the 1 KB page mask per call. Calls execute up to 100000
  guest instructions per budget chunk, so the copy is negligible; an earlier
  direct 16 KB table lookup avoided the copy but measured ~6% slower on this
  host (layout/branch effects). 1 KB page granularity means a hot code page
  sharing `(pc>>10)&1023` with a rare PC still takes the slow checks; that is
  behaviour-safe and included in the measurements.
* The fast reciprocal is exact for the documented PS1 coordinate range; a
  future GPU feature that feeds larger vertices (outside the 11-bit coordinate
  and 11-bit origin limits) would need to widen `fastDiv` (easy: raise the
  34-bit constant) or fall back to division.
* `TriLinear::init` takes the rounding bias as a parameter: `u`/`v` pass
  `area/2` (as the original did) and Gouraud RGB shading passes 0 (the
  original floor-divided the shade). An earlier draft rounded the shade too;
  the differential fuzz test caught the one-step channel differences.
* `TriRaster` instantiates raster loops per texture/gouraud/unmod/blend
  combination (+54 KiB module code, +0.9 s clang compile). Textured
  `0x64..0x67` rectangles still use the original generic per-pixel `texel` /
  `paint` path.
* `mix()` assumes no guest SPU register writes during one `AudioFrame`
  (true in this runtime; the mixer is not called concurrently with `run()`).
* Existing `recompdata/runtime-v3` modules keep working with the launcher
  (module API and 3676196-byte Machine layout unchanged). To receive these
  module optimizations in an existing portable install, rebuild the runtime
  (remove/rename `recompdata/runtime-v3` or run setup again; profile and saves
  are preserved). The Windows build needs a fresh module compile as usual.
* Not changed: the 320×240→window software present (~0.65 ms CPU at
  1040×720), RGB24 conversion (0.054 ms; a LUT/split version changed code
  layout and measured slower), rewind history copy (~3% average, visible in
  p95 tail), and generated `page*()`/`step()` dispatch (~11% remaining).
