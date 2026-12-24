# 60 fps motion smoothing

An optional presentation mode that shows 60 pictures per second on a 60 Hz
display while the emulated game keeps its original timing.

## What the game does without it

The game runs on a 59.94 Hz NTSC clock and the launcher gives it one 60 Hz tick
per host frame. In the field and in menus the game redraws the picture every
second tick (30 pictures per second), and some battle effects redraw even less
often. The raw picture stream handed to the launcher is therefore:

    A A B B C C ...

The option is **off by default**, so this is what players get unless they turn
it on.

## Turning it on

**Settings → Display → "60 fps: smooth motion"** (in Portuguese:
Configurações → Exibição → "60 fps: movimento suave"). The choice is saved in
`launcher.json` as `"fps60": true` and is translated in all ten launcher
languages. It only applies to normal-speed gameplay (`playing && rate == 1`);
fast-forward, rewind, menus and the smoke tests keep the raw frames.

## How it works

The presentation step lives in `src/launcher/fps60.hpp` and is called from the
launcher only when copying the game picture into the SDL texture. The emulated
machine, the host RGB buffer, the audio stream, saves and widescreen mode are
not touched. The displayed stream becomes:

    A A M(A,B) B M(B,C) C ...

* **Global motion detection.** Consecutive pictures are compared on a luma
  grid; a block search over ±12 px horizontally and ±8 px vertically finds the
  pan vector. A pan is accepted only when it matches tightly, improves clearly
  over leaving the picture in place, and removes at least a quarter of the
  error. Static screens, dialogue/typewriter text, menus, scene cuts, fades and
  sprite-only animation fail those checks and pass through unchanged.
* **Midpoint picture.** The in-between image samples both real frames at half
  the displacement, so it shows a real intermediate position instead of a
  cross-fade ghost. Even shifts copy exact pixels; odd shifts interpolate
  bilinearly along the fractional axis.
* **Safe passthrough.** When every tick already brings a new picture (native
  60 Hz), when pictures last four ticks (15 Hz), when the picture is static, or
  when the requested width is outside 320–560 px, the raw frames are passed
  through untouched.
* **Trade-off.** While a pan is interpolated, the newest real frame appears one
  tick later (16.7 ms), because the midpoint needs the next picture. In return
  the pan has an intermediate position at 60 Hz.

## Measurements

Pan benchmark on the synthetic full-width scrolling pattern (8 s, 240
pictures at 30 Hz = 480 ticks at 60 Hz, 239 pans), single core, `-O2`:

| width | pan vector | midpoint build | average per 60 Hz tick | transition tick mean | transition tick max | worst tick vs 16.67 ms |
|-------|------------|----------------|------------------------|----------------------|---------------------|------------------------|
| 320×240 | (4,0) px | 317 µs | 0.34 ms | 0.65 ms | 0.70–0.76 ms | ≈4.5 % |
| 560×240 | (4,0) px | 557 µs | 0.60 ms | 1.17 ms | 1.27–1.30 ms | ≈7.8 % |

With the option off the launcher does no picture work at all (only a state
reset of the helper; the host picture is uploaded directly as before), so the
frame output and hashes are identical to the original path.

Real game capture (pt-BR prologue street pan, `bench_scenes` plan, 40
consecutive ticks): the raw stream was 30 Hz (`A A B B …`), the detected pan was
`(1,0)` px with best luma error 0, and `Smooth60` produced midpoints every
second picture. Mean absolute frame difference: `|A−B| = 3.04`, `|M−A| = 1.58`,
`|M−B| = 1.58` — the interpolated frame sits halfway between the two real
frames.

![A, midpoint and B for a real 1 px game pan](screenshots/60fps-interpolation.png)

![Zoomed detail of the same midpoint](screenshots/60fps-interpolation-zoom.png)

## Verification

`LondonRecompiled --smoke` runs `verify60fps()`:

* detects pan vectors (4,0), (−1,0), (0,3), (0,−1) and (3,2) on synthetic
  frames and rejects a static frame and a scene cut;
* checks the 30 Hz cadence `A A B B C C` → `A A M(A,B) B M(B,C) C` for real
  frames in place and both midpoints pixel-for-pixel, and checks the host RGB
  input is never mutated;
* checks passthrough for static scenes, a native 60 Hz stream and a 15 Hz
  cadence;
* checks the widescreen 560 px path, including the exact midpoint;
* checks option persistence in `launcher.json` (default off, on, off, restore).

Run the headless checks from `build-linux/play`:

```sh
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./LondonRecompiled --smoke && ./LondonRecompiled --verify
```

With the option off the launcher is byte-for-byte the same presentation path as
before this feature, so the `--verify` frame hashes are the unchanged baseline.

## Limits

* Interpolation is applied only to picture presentation — never to logic,
  timing, audio or saves. Replays and frame hashes are unaffected.
* Scenes whose motion is not a global pan (sprite-only movement, text,
  menus, battle effects, fades) intentionally keep their original frames and
  30 Hz look instead of being blended.
* The midpoint path is limited to 320–560 px wide pictures; wider/narrower
  custom sizes pass through unchanged.
