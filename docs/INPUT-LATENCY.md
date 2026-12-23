# Input latency (feature: "input lag zero")

Request: immediate response of keyboard/gamepad controls. This document audits
the whole path from an SDL event to a changed picture, records the measured
baseline, and describes the low-latency pacing added to the launcher.

## Pipeline audit

Everything runs in `src/launcher/launcher.cpp` (`App`); `host.cpp` receives the
final button mask and the emulated runtime reads it from the pad register.

1. **Event pump** – once per loop iteration `App::events()` calls
   `SDL_PollEvent` until the queue is empty. SDL updates the keyboard state and
   the gamepad/joystick state there (`SDL_PumpEvents` → `SDL_UpdateJoysticks`).
2. **Input sampling** – at the beginning of `App::frame()`, before the tick,
   `playRate()` and `input()` read `SDL_GetKeyboardState` and
   `SDL_GetGamepadButton/Axis` and build the PS1 pad mask (all 14 actions plus
   the left stick). There is no filtering, dead-zone smoothing or event
   buffering beyond the configured dead zone (22%).
3. **Tick** – `host("playTick", ..., controls, ...)` → `Game::tick(keys)` in
   `host.cpp` writes `~keys` to the emulated pad register **before** running the
   console frame (`put(m.at(m.pad), ~keys)`), so the frame being emulated sees
   the new input on that same tick.
4. **Presentation** – `frame()` draws the 320×240 buffer into the window
   renderer, then `SDL_RenderPresent`. With the default `vsync` setting
   (`SDL_SetRenderVSync(renderer, 1)`) present blocks until the next display
   refresh.
5. **Pacing** – after present the loop sleeps with `SDL_DelayPrecise` to a fixed
   60 Hz grid (`1e9/60` ns per frame); idle launcher menus drop to 30 Hz when
   "eco" is on.

Consequences measured with the probe (`tools/dev/probe_input_lag.cpp`):

* A press that arrives anywhere before the next poll is included in the **very
  next `playTick`** (0 skipped ticks). The host pipeline adds no frame of its
  own. Press → tick end is only the wait for the next 60 Hz boundary plus the
  tick (~3–4 ms in headless tests).
* What remains is the wait for the next poll (0–16.7 ms at 60 Hz), the display
  refresh (0–16.7 ms at 60 Hz with vsync), and the emulated game's own reaction
  time. In the field scenes the picture changed 4–5 ticks after the applied
  tick (walking and dialogue advance); that delay is the game's logic/animation
  and is identical in English, Japanese and pt-BR. Changing it would change
  the 60 Hz simulation, so it is out of scope.
* Idle launcher menus with `eco` (default on) run at 30 Hz, so a menu key or
  gamepad press waited up to 33 ms for the next poll before anything changed.
* With `vsync` on a 60 Hz display the tick starts immediately after the vblank
  (present returns there) and its frame is shown one full refresh later: a
  press waited on average 1.5 display frames (~25 ms) to be shown.

## What changed (`src/launcher/launcher.cpp`)

`App::FrameClock` now owns the frame deadline; the 60 Hz / 30 Hz grid itself is
unchanged (same integer periods, so replay, rewind and smoke timing are
untouched). Two behaviours were added under the new display option
**"Low input latency" / "Baixa latência dos controles"** (`lowLatency`,
default on, persisted in `launcher.json`, checkbox in Settings → Display next
to "Save power in menus"):

1. **Menus wake on input.** While waiting for the next idle menu slot, the loop
   pumps events in 2 ms slices (`FrameClock::waitInput`) and returns as soon as
   any SDL event is queued. The queued event is left in place for `events()`;
   the early frame does not advance the scheduled slot. Menu response is no
   longer tied to the 30 Hz eco rate (or the 60 Hz grid with eco off). Cost
   measured on this host: ~0.3–1 % of one core while idle in a menu (2 ms
   `SDL_DelayNS` slices + `SDL_PumpEvents`).
2. **Late ticks on vsync'd 60 Hz-multiple displays.** When `SDL_RenderPresent`
   keeps blocking on a refresh (8 consecutive presents of ≥1 ms) and the
   current display refresh is a multiple of 60 Hz (60, 120, 180, 240 — checked
   with `SDL_GetCurrentDisplayMode`), the gameplay tick starts late in the
   interval instead of right after the vblank: the deadline is
   `present_return + period − lead`, where `lead` is the slowest of the last 16
   frames (frame start → present call) plus 1.5 ms, clamped to 3–12 ms. The
   tick now finishes just before the next vblank, so the frame is shown at
   *that* refresh instead of one refresh later. If a tick ever overruns `lead`
   it misses the vblank as before; if the display is not a 60 Hz multiple
   (144, 165, 75…), or present does not block (hidden window, software
   renderer without vsync), or the option is off, the previous fixed-grid
   schedule is used unchanged.

The number and timing of simulated frames are identical in both modes: input
is applied to the same tick it would have been applied to before; only *when
inside the 60 Hz slot* the tick runs (and therefore when its picture reaches
the screen) changes. `--smoke` verifies the clock arithmetic, the early menu
wake and the option persistence (`verifyLatency()`), and `--verify` /
`test_script_ui` still pass unchanged.

Also added: `locales/*` key `lowLatency` (all 10 locales), the probe, and this
document.

## Measurements

Host: Linux x86_64, Release (`-O3`), private build of `host.cpp` +
`launcher.cpp` at the commit that adds this feature, `SDL_VIDEODRIVER=dummy
SDL_AUDIODRIVER=dummy`, test profile with a field autosave and a dialogue
scene. `PROBE_LOW_LATENCY=0` is the previous behaviour. "Model vsync" makes
`SDL_RenderPresent` block to the next 60 Hz vblank exactly like a 60 Hz display;
"uniform" is the expected latency of a press arriving at a random point of the
frame cycle (sampled at the next poll, shown with that frame's present).

### Gameplay pipeline, headless present (EN, field, gamepad D-pad right / keyboard)

| case | skipped ticks | press → poll | press → tick end | press → present |
|------|--------------:|-------------:|-----------------:|----------------:|
| gamepad, old pacing (`low_latency=0`) | 0 | 6.04 ms | 8.72 ms | 10.01 ms |
| gamepad, `low_latency=1` | 0 | 6.17 ms | 8.84 ms | 10.18 ms |
| keyboard, `low_latency=1` | 0 | 6.16 ms | 8.78 ms | 10.13 ms |

Loop period 16.666 ms (p50/p95), tick 3.18 ms mean, event pump 0.01 ms. The
press was injected half-way through the frame wait, so "press → poll" is the
remaining half slot (6 ms); the input is in the very next tick.

### Gameplay on a modeled 60 Hz vsync display (field, gamepad)

| edition | old: mean / worst | new: mean / worst | skipped ticks |
|---------|------------------:|------------------:|--------------:|
| English | 25.00 / 33.60 ms | 14.37 / 23.03 ms | 0 |
| pt-BR | 25.00 / 33.44 ms | 14.66 / 23.40 ms | 0 |
| Japanese | 25.00 / 33.42 ms | 14.28 / 22.97 ms | 0 |

Same numbers for all three editions; tick time unchanged (3.2–3.6 ms mean,
p95 4.4–4.9 ms). The press is displayed about one refresh (16.7 ms) earlier on
average, up to a full refresh at the worst point of the cycle.

### Launcher menu (eco 30 Hz, key or virtual gamepad)

| case | old wake | new wake |
|------|---------:|---------:|
| key arriving during the wait (SDL timer) | 9.40 ms mean / 9.93 max | 1.46 ms mean / 1.67 max |
| virtual gamepad | 9.21 ms mean / 9.44 max | 0.01 ms* |
| first changed ImGui focus frame | 57.6 ms | 31.6 ms |

\* the gamepad press is queued just before the wait starts; a press arriving
during the 2 ms slice wait wakes within ≤2 ms. Before, a menu press waited for
the next 30 Hz slot: 0–33 ms (mean 16.7 ms), or the remaining part of the wait
for the measured 50 %-phase press (9.4 ms). The focus-frame number includes
the probe's own software-rendered 480×270 present (~15 ms in dummy video) and
ImGui's navigation update.

### In-game visible response (after the applied tick)

Field autosave: pixels change 3.67 ticks after the applied tick (max 6, EN/pt-BR/ja);
dialogue scene: 5 ticks for EN, pt-BR and Japanese. The host adds 0 ticks.

## Reproduce

```sh
export PATH="$HOME/tools/bin:$PATH"
# private build of the launcher pieces (or use the normal build-linux tree):
#   host.o + launcher.o + ImGui objects -> play/LondonRecompiled
#   host.o + probe_input_lag.o + ImGui objects -> play/probe_input_lag
# (probe_input_lag.cpp includes src/launcher/launcher.cpp; see the header of
#  tools/dev/probe_input_lag.cpp and docs/PERF-PTBR.md for the object layout)
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
R=/path/to/private/testroot          # disc.iso link, autosave/, slot4/

# gameplay pipeline, headless
LONDON_TEST_ROOT=$R PROBE_SCENE=auto PROBE_BUTTON=14 PROBE_HOLD=12 \
  PROBE_FRAMES=200 PROBE_PRESS_AT=60 PROBE_PRESS_EVERY=60 PROBE_PRESSES=3 \
  ./probe_input_lag --smoke

# same on a modeled 60 Hz vsync display, old vs new pacing
LONDON_TEST_ROOT=$R PROBE_SCENE=auto PROBE_BUTTON=14 PROBE_HOLD=12 \
  PROBE_MODEL_VSYNC=1 PROBE_LOW_LATENCY=0 PROBE_FRAMES=240 \
  PROBE_PRESS_AT=60 PROBE_PRESS_EVERY=60 PROBE_PRESSES=3 ./probe_input_lag --smoke
LONDON_TEST_ROOT=$R PROBE_SCENE=auto PROBE_BUTTON=14 PROBE_HOLD=12 \
  PROBE_MODEL_VSYNC=1 PROBE_LOW_LATENCY=1 PROBE_FRAMES=240 \
  PROBE_PRESS_AT=60 PROBE_PRESS_EVERY=60 PROBE_PRESSES=3 ./probe_input_lag --smoke

# launcher menu: key arriving during the wait (timer), old vs new
LONDON_TEST_ROOT=$R PROBE_MENU=1 PROBE_TIMER=1 PROBE_WINDOW=480x270 \
  PROBE_LOW_LATENCY=0 PROBE_FRAMES=220 PROBE_PRESS_AT=40 \
  PROBE_PRESS_EVERY=30 PROBE_PRESSES=5 PROBE_HOLD=2 ./probe_input_lag --smoke
LONDON_TEST_ROOT=$R PROBE_MENU=1 PROBE_TIMER=1 PROBE_WINDOW=480x270 \
  PROBE_LOW_LATENCY=1 PROBE_FRAMES=220 PROBE_PRESS_AT=40 \
  PROBE_PRESS_EVERY=30 PROBE_PRESSES=5 PROBE_HOLD=2 ./probe_input_lag --smoke
```

Probe options are listed at the top of `tools/dev/probe_input_lag.cpp`
(`PROBE_SCENE=auto|slot4|new`, `PROBE_EDITION=en|pt-BR|ja`,
`PROBE_DEVICE=gamepad|keyboard|pad`, `PROBE_PHASE`, `PROBE_MODEL_VSYNC`,
`PROBE_TIMER`, …). It drives the real `App::frame/menu/events` code and the
same `App::FrameClock` pacing; the only test-only pieces are the virtual
gamepad, a synthetic keyboard state (`SDL_GetKeyboardState` buffer) and, for
menu key tests, an SDL timer that pushes a key event while the loop waits.

## Limitations / notes

* The 144 Hz Wayland/OpenGL display of the development host is not a multiple
  of 60, so `displayVblank60()` is false there and gameplay keeps the plain
  60 Hz grid (input independently arrives before a tick boundary: one frame
  average at that refresh); only the menu wake applies. 60/120/180/240 Hz
  displays get late ticks.
* Late ticks rely on `SDL_RenderPresent` actually blocking on the refresh
  (native vsync). A hidden window, a driver that returns immediately or the
  dummy video driver never enters that mode and keeps the old schedule.
* Headless numbers come from SDL's dummy video/audio drivers; the display
  path was modelled in the probe and in `verifyLatency()` rather than measured
  on a physical panel.
* Replay/rewind save and replay the same frame sequence: `run()` still calls
  `frame()` once per 60 Hz tick, menus still tick at 30 Hz, and the probe's
  `skipped ticks` stayed 0 for EN, pt-BR and Japanese.

## Tests

* `./LondonRecompiled --smoke` — PASS, includes the new
  `PASS input latency: frame grid, early menu wake, late vsync ticks
  (60 Hz model mean 25 -> 14.8333 ms, worst 31.25 -> 21.0833 ms) and option
  persistence`.
* `./LondonRecompiled --verify` — PASS (12418/12418 records, 100 menus,
  131 pages, EN + pt-BR rewind/replay).
* `tools/dev/test_script_ui.cpp` — PASS, `12398/12398` static package entries
  replaced in RAM.
* Portable build check: `launcher.cpp` compiles with `-DLONDON_PORTABLE` (no
  launcher interface changes; the portable package uses the same file).
  `scripts/test-portable.sh` needs a packaged build and was not run here.
