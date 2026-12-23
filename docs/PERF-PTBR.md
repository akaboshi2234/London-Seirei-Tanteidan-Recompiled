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

## v0.5.2: full-game audit (frame time, FPS, input latency)

The v0.5 fixes above were measured with `bench_menus` (menus only). To audit
every scene and the real launcher loop, two deterministic drivers are used:

* **`tools/dev/bench_scenes.cpp`** – `bench_scenes <en|pt|ja> <scenario>`
  drives `dispatch("playTick")` like the launcher with a fixed key script
  (plans in `scenarioPlan()` or `--plan FILE`): `title`, `opening` (new game:
  logos, title, prologue narration, field), `field_fresh`, `field`, `dialogue`
  (chapter replay), `equip`, `items`, `status`, `battle`, `shop`, `save`,
  `load`, `transition`. It prints mean/p50/p95/p99/max ms/frame, synthetic FPS
  (`1000/mean`), `slow_ops(>=2ms)`, `slow_frames(>=8ms)` (whole run, including
  warm-up), patched-range counters and SHA-256 of guest RAM, the last 320×240
  frame and rendered captions. `--breakdown` splits tick/patch/view/caption;
  `--out DIR [--every N]` writes PPM captures.
* **`tools/dev/probe_input_lag.cpp`** – drives the real launcher `App` loop
  headless with a virtual gamepad, injects the press in the middle of the
  60 Hz frame wait and reports press→poll, press→tick start, press→tick end,
  `playticks_before_apply` and frame time. (Shared with the launcher
  input-latency work; the numbers below used the probe's original gamepad
  mode with `PROBE_EDITION`, `PROBE_FRAMES=240`, `--smoke`.)

Setup: Linux x86_64, 6 cores, Release `-O3`, `taskset -c 3`,
`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`; a clean copy of the private
test profile per run (`cp -a --reflink=always`). Before = `999d150` (v0.5.1),
after = `7ee5a51` + `46bf1d2` (HEAD when measured). "no fast-load" is the same
after build with `LONDON_NO_FAST_LOAD=1`.

### What changed (v0.5.2)

* **`7ee5a51` – disc verification cache.** `Module::open` SHA-256-hashed the
  whole 238 MB image on every launch/edition switch. `discIdentity()` samples
  16 KB at five positions (start, 1/4, 1/2, 3/4, end) and keys a cache by
  image path, size, mtime and samples; a hit compares the stored expected hash;
  a miss hashes the complete image and stores it in
  `<profile>/disc-verified.json`. `--verify` and `LONDON_FULL_VERIFY=1` always
  re-hash the full image.
* **`7ee5a51` – automatic saves in the background.** Battle-end/area autosaves,
  chapter snapshots and the autosave preview wrote and hashed 3.67 MB
  synchronously inside the frame (75–1035 ms hitches). `saveInBackground()`
  captures the payload and preview synchronously (CPU snapshot + 230 KB
  software render) and hands file I/O, MAC, rotation (`quick.lstr` →
  `previous.lstr`) and the preview file to one FIFO writer thread (Linux
  `SCHED_IDLE`). Every host op except `playTick`/`tick`, and process exit,
  flush it (`flushPendingSaves()`), so save listings and `load` always see
  settled files.
* **`46bf1d2` – fast-forward load fades.** `dispatch("playTick")` recognises a
  load fade (scene/map/chapter/mode change, mode 1/6 fade ≥ 64, or a second
  changing mode-0 fade ≥ 64) and runs the remaining fade ticks back-to-back
  with neutral input and no intermediate RGB renders, calling
  `patchEnglishDialogue` between ticks like the normal loop. Static dark
  overlays (battle result at fade 32, menus waiting for input) keep waiting.
  Cap 240 ticks, 60-tick stall guard; the first render after the warp is
  redrawn from the final CPU state; `LONDON_NO_FAST_LOAD=1` restores
  frame-by-frame playback.

### Frame times (ms/frame)

pt-BR, 13 scenarios (measured window; `fps` = 1000/mean, synthetic headless):

| cenário     | v0.5.1 m / p50 / p95 / max | agora m / p50 / p95 / max | fps m antes→agora | sem fast-load m / max |
|-------------|----------------------------|---------------------------|-------------------|-----------------------|
| title       | 2.68 / 2.87 / 3.17 / 3.4  | 2.72 / 2.88 / 3.21 / 3.9  | 373 → 368         | 2.66 / 3.7            |
| opening     | 3.60 / 2.93 / 5.69 / 636.8| 3.39 / 2.88 / 5.62 / 173.5| 278 → 295         | 3.10 / 27.8           |
| field_fresh | 4.14 / 4.39 / 6.19 / 6.9  | 4.07 / 4.32 / 6.20 / 7.1  | 242 → 246         | 4.06 / 7.5            |
| field       | 3.76 / 3.79 / 6.28 / 6.7  | 3.72 / 3.71 / 6.17 / 6.7  | 266 → 269         | 3.70 / 6.9            |
| dialogue    | 3.62 / 3.55 / 5.99 / 6.4  | 3.58 / 3.53 / 5.90 / 6.4  | 276 → 279         | 3.54 / 6.2            |
| equip       | 3.96 / 2.66 / 6.52 / 8.1  | 3.79 / 2.61 / 6.11 / 7.2  | 253 → 264         | 3.79 / 7.2            |
| items       | 3.92 / 2.84 / 6.44 / 8.1  | 3.83 / 2.62 / 6.24 / 7.5  | 255 → 261         | 3.88 / 7.6            |
| status      | 3.93 / 2.80 / 6.43 / 7.8  | 3.80 / 2.76 / 6.13 / 7.6  | 254 → 263         | 3.85 / 8.0            |
| battle      | 5.80 / 3.99 / 6.03 / 234.6| 5.03 / 3.84 / 5.51 / 191.4| 172 → 199         | 3.77 / 14.3           |
| shop        | 3.36 / 2.59 / 5.36 / 6.6  | 3.28 / 2.72 / 5.19 / 6.0  | 298 → 305         | 3.22 / 5.9            |
| save        | 3.81 / 4.22 / 4.83 / 5.1  | 3.75 / 4.45 / 4.75 / 5.1  | 262 → 267         | 3.66 / 4.8            |
| load        | 3.53 / 3.90 / 4.65 / 5.1  | 3.53 / 4.00 / 4.71 / 4.8  | 283 → 283         | 3.52 / 4.9            |
| transition  | 3.45 / 2.19 / 5.51 / 5.7  | 3.44 / 2.27 / 5.54 / 5.9  | 290 → 291         | 3.56 / 6.2            |

EN and JA, mean / p95 before → after (from the same matrix, 39 runs):

| cenário     | EN antes → depois | JP antes → depois |
|-------------|-------------------|-------------------|
| title       | 2.36/3.23 → 2.32/2.86 | 2.31/2.73 → 2.29/2.78 |
| opening     | 3.62/5.28 → 2.95/5.13 | 3.98/5.17 → 2.90/5.12 |
| field_fresh | 3.72/5.98 → 3.70/5.95 | 3.61/5.75 → 3.56/5.73 |
| field       | 3.81/6.34 → 3.69/6.13 | 3.80/6.34 → 3.72/6.23 |
| dialogue    | 3.61/5.95 → 3.54/5.84 | 3.63/5.97 → 3.56/5.91 |
| equip       | 3.47/5.89 → 3.40/5.76 | 3.50/5.96 → 3.39/5.72 |
| items       | 3.51/6.05 → 3.40/5.79 | 3.52/5.99 → 3.42/5.84 |
| status      | 3.47/5.89 → 3.39/5.76 | 3.52/5.96 → 3.38/5.73 |
| battle      | 12.55/6.24 → 4.37/4.09| 4.93/5.92 → 4.40/4.13 |
| shop        | 3.06/4.99 → 2.82/4.70 | 2.95/5.04 → 2.89/5.01 |
| save        | 3.35/4.41 → 3.32/4.25 | 3.32/4.33 → 3.34/4.24 |
| load        | 3.19/4.30 → 3.15/4.28 | 3.14/4.35 → 3.30/4.36 |
| transition  | 3.46/5.61 → 3.51/5.80 | 3.49/5.62 → 3.41/5.52 |

Frame times are identical across languages within noise (±0.15 ms); "load" JA
after includes the fresh-profile-path rehash outside the measured window (not
in the frame numbers above; see startup ops).

Worst measured frame (max, ms) – where the regressions were:

| cena        | EN antes → agora (sem fast-load) | PT antes → agora (sem fast-load) | JP antes → agora (sem fast-load) |
|-------------|----------------------------------|----------------------------------|----------------------------------|
| opening     | 941.9 → 143.0 (10.4)             | 636.8 → 173.5 (27.8)             | 1862.2 → 140.6 (16.7)            |
| field_fresh | 6.6 → 7.3 (7.1)                  | 6.9 → 7.1 (7.5)                  | 6.8 → 6.6 (6.4)                  |
| battle      | 1034.6 → 164.9 (9.7)             | 234.6 → 191.4 (14.3)             | 193.4 → 165.6 (9.7)              |
| shop        | 82.9 → 5.5 (5.7)                 | 6.6 → 6.0 (5.9)                  | 6.5 → 5.9 (5.5)                  |

Every other scene had max ≤ 8.1 ms before and after. With fast-load, the
remaining 140–191 ms frames are the fade warp itself: the fade frames are
skipped (no intermediate renders) and paid for back-to-back in one host tick;
`LONDON_NO_FAST_LOAD=1` removes them (max ≤ 28 ms) at the cost of playing all
fade frames at 60 Hz. Without a warp the worst frame in the whole matrix is
27.8 ms; typical p95 is 5–6 ms, giving 240–370 synthetic fps (headless, no
vsync; the launcher still presents at 60 Hz).

Startup and load host operations `slow_ops` (pt-BR; time in ms, outside or
inside the first frame depending on the op):

| operação                                   | v0.5.1            | agora                    |
|--------------------------------------------|-------------------|--------------------------|
| `new` (abrir módulo + novo jogo)           | 1770.6 – 1793.5   | 7.7 – 8.5                |
| `replay:0` (snapshot de capítulo + módulo) | 3697.5            | 1939.0                   |
| `load:3` / `load:4` (carregar save)        | 1945 – 2023       | 174 – 216                |
| `loadfile:*` (batalha/loja/load)           | 1927 – 1962       | 183 – 203 (1 pico de 584, ruído de I/O) |
| JP `new`, primeiro launch num perfil novo  | 1769.6            | 1769.6 (miss; 7.9 no 2º launch no mesmo caminho) |

The English/pt-BR editions hash `generated/english/disc.iso` (fixed path), so
their second launch hits the cache directly. The Japanese clean disc lives at
`<profile>/disc.iso`; the identity includes the image path, so a profile copied
or moved to another path hashes the original disc once, then hits.

### Tempo de load em pontos-chave (espera antes → depois)

Sonda dedicada (`probe.cpp` + planos do `bench_scenes`) com o mesmo script em
v0.5.1 e agora, a 60 Hz: a espera de uma transição é o número de frames de
fade × 16,67 ms; com fast-load os frames de fade viram um único tick de warp
(ms reais medidos headless, sem renderizar os frames intermediários).

| ponto                                        | v0.5.1 (espera)                     | agora (fast-load)                         |
|----------------------------------------------|-------------------------------------|-------------------------------------------|
| troca de mapa (Prologue → esgoto)            | 55 frames de fade = 0,92 s (+36 ms de leitura e 72 ms de autosave) | 1 tick: 155 (EN) / 184 (PT) / 156 (JA) ms |
| entrar em batalha                            | 67 frames = 1,12 s (+ frame de 123 ms) | 1 tick: 181 / 216 / 178 ms             |
| sair da batalha (resultado → campo, EN)      | 53 frames de fade = 0,88 s          | 1 tick de 170 ms (hostFrames 241 → 188)   |
| abertura/capítulo (pior frame de `opening`)  | 942 (EN) / 637 (PT) / 1862 (JP) ms  | 143 / 174 / 141 ms                        |
| abrir menu pesado (equipar/itens/status)     | sem espera; 3,9–4,0 ms/frame        | sem espera; 3,8 ms/frame                  |
| carregar save (`load:3`/`load:4`)            | 1,95–2,02 s                         | 0,17–0,22 s                               |
| novo jogo/abrir módulo (`new`)               | 1,77–1,79 s                         | 0,008 s                                   |

Na troca de mapa o autosave síncrono antigo (frame de 72 ms) também sai da
frente: vira escrita em background. `LONDON_NO_FAST_LOAD=1` restaura o pacing
original; os 39 runs em EN/JA/pt-BR ficam byte-idênticos à v0.5.1.

### pt-BR overhead breakdown (`--breakdown`, direct tick path)

| cena        | EN tick | PT tick | PT patch (host) | delta tick |
|-------------|--------:|--------:|----------------:|-----------:|
| title       | 2.10    | 2.40    | 0.10            | +0.30      |
| opening     | 2.60    | 2.90    | 0.10            | +0.30      |
| field_fresh | 3.50    | 3.90    | 0.10            | +0.40      |
| field       | 3.61    | 3.62    | 0.00            | +0.01      |
| dialogue    | 3.52    | 3.49    | 0.00            | -0.03      |
| equip       | 3.29    | 3.60    | 0.10            | +0.31      |
| items       | 3.29    | 3.60    | 0.10            | +0.31      |
| status      | 3.29    | 3.70    | 0.10            | +0.41      |
| battle      | 3.10    | 3.50    | 0.10            | +0.40      |
| shop        | 2.68    | 3.00    | 0.10            | +0.32      |
| save        | 3.09    | 3.40    | 0.06            | +0.31      |
| load        | 2.85    | 3.21    | 0.06            | +0.36      |
| transition  | 3.33    | 3.37    | 0.00            | +0.04      |

`patch` is the host's whole `patchEnglishDialogue` (active-block hash, scan
dirty check, range validation) – 0.06–0.10 ms/frame even with 717–899 patched
ranges. `view` and `caption` are 0.00 in every scene. The residual +0.3–0.4 ms
in text-heavy scenes is inside the module's tick (text hooks/glyph layout for
the longer translated strings), unchanged by the host work and far below the
16.7 ms 60 Hz budget. Scenes without active text (field, dialogue after the
text has settled, transition) run at EN speed.

### Input latency

Probe: 240 frames at 60 Hz (period p50 16.667 ms), 5 presses per run, 2 runs
per build/edition, press injected at the middle of the remaining wait, button
evaluated by the launcher's `input()` each loop iteration:

| edição | build | latência m / p50 / p95 (ms) | `playticks_before_apply` | frame m (ms) |
|--------|-------|-----------------------------|--------------------------|--------------|
| pt-BR  | v0.5.1 | 8.12 / 8.09–8.70 / 9.23–9.26 | 0 | 4.06 |
| pt-BR  | agora  | 8.18 / 8.14–8.22 / 9.34      | 0 | 4.07 |
| EN     | v0.5.1 | 10.59 / 10.99–11.11 / 12.07–12.09 | 0 | 3.64 |
| EN     | agora  | 10.49 / 11.18–11.28 / 11.64–11.76 | 0 | 3.61 |

No input buffer was added or removed: in every run the press is already in
the controls mask of the very next `playTick` (`playticks_before_apply=0`;
press→poll ~3.3 ms pt / ~6.3 ms en because the injection point is a fraction
of the remaining wait). The EN mean is larger only because EN frames end
~0.45 ms earlier, so the same mid-wait press lands earlier within the 60 Hz
wait; both editions respond on the next loop iteration and the commits did
not change input latency.

### Correctness (v0.5.2)

* 13 scenarios × 3 languages (39 runs): with `LONDON_NO_FAST_LOAD=1` the
  `ram_sha`, `frame_sha`, `caption_sha`, `patchedRanges`, `extraAccents` and
  `pageRegion` are byte-identical to v0.5.1 in all 39 runs. Default (fast-load)
  matches everywhere except `opening`, `field_fresh`, `battle` and `load` –
  exactly the plans that contain a fade warp; the warp skips intermediate fade
  frames, so the state at a fixed host-frame count is further along.
* `--smoke` PASS; `--verify` PASS (10 checks, 12418/12418 records, page
  archive 131/131, music 27 tracks); `test_script_ui` PASS (12398/12398 static
  entries); `test_skills` PASS (794 slots, 1484 total, 0 failures);
  `test_battle` PASS; `tests/save_progress` 15 PASS; `tests/memcard` 7 PASS;
  `tools/dev/test_visible.py` 8 tests OK.
* pt-BR prints captured from this build: title menu (`Continuar` / `Novo
  Jogo`), opening narration with accents (`Londres, século XIX...`), battle
  `Vitória!`; see `--out` in `bench_scenes`.

### Reproduce (v0.5.2)

```sh
# from build-linux/play, after `ninja -C build-linux program program_en LondonRecompiled`
c++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/bench_scenes.cpp \
    -o build-linux/play/bench_scenes -lSDL3
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
root=$(mktemp -d); cp -a /path/to/private/profile/. "$root/"
LONDON_TEST_ROOT="$root" taskset -c 3 ./bench_scenes pt equip --breakdown
LONDON_TEST_ROOT="$root" taskset -c 3 ./bench_scenes pt battle
LONDON_TEST_ROOT="$root" LONDON_NO_FAST_LOAD=1 taskset -c 3 ./bench_scenes pt battle
LONDON_TEST_ROOT="$root" taskset -c 3 ./bench_scenes pt equip --out shots/equip --every 80

# input probe (shared with the launcher input-latency work; see docs/INPUT-LATENCY.md)
c++ -O3 -DNDEBUG -std=gnu++20 -I vendor -I vendor/imgui -I vendor/imgui/backends \
    tools/dev/probe_input_lag.cpp host.cpp vendor/imgui/imgui.cpp \
    vendor/imgui/imgui_draw.cpp vendor/imgui/imgui_widgets.cpp \
    vendor/imgui/imgui_tables.cpp vendor/imgui/backends/imgui_impl_sdl3.cpp \
    vendor/imgui/backends/imgui_impl_sdlrenderer3.cpp \
    -o build-linux/play/probe_input_lag -lSDL3
LONDON_TEST_ROOT="$root" PROBE_EDITION=pt-BR PROBE_FRAMES=240 \
    taskset -c 3 ./probe_input_lag --smoke
```

### Trade-offs (v0.5.2)

* Fast-load trades a burst of emulated ticks for skipped fade frames: worst
  frame becomes 140–191 ms when a warp triggers (vs ≤ 28 ms with
  `LONDON_NO_FAST_LOAD=1`), and input pressed during the warp is serviced on
  the next host frame. Rewind history only records host frames, so a rewind
  during a transition returns to the frame before the warp. The cap (240
  ticks) and stall guard (60 ticks without fade/read/map/chapter/mode change)
  bound the burst.
* Disc cache trusts path+size+mtime+5 sample hash to decide whether to redo
  the full SHA-256; a crafted image with the same metadata and samples could
  reuse a cached result on normal launches. `--verify` and
  `LONDON_FULL_VERIFY=1` always hash the complete image, and the cache only
  ever stores a hash that was verified once for that identity.
* Background saves capture the snapshot synchronously but perform MAC, write,
  rotation and preview in the worker; all host ops except `playTick`/`tick`
  and process exit wait for it. Killing the process before the write completes
  leaves the previous save valid but can lose the newest autosave; a write
  that fails is reported on the next flushing op.
* `patchedRanges` grows with copied translated strings (717–899 in text-heavy
  scenes); `ptSyncPatchedRanges` validates them per frame in ~0.1 ms total.
  The remaining pt-BR delta is module-side text drawing, not host patching.
