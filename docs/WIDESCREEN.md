# Experimental widescreen

Select **Modern** in Settings for automatic widescreen. To choose a fixed ratio, use **Settings → Display**.

| Mode | Requested internal size |
| --- | --- |
| Original 4:3 | 320 × 240 |
| 16:10 | 384 × 240 |
| 16:9 | 427 × 240 |
| 21:9 | 560 × 240 |
| Adaptive | 320–560 × 240 in landscape, 320 × 240–800 in portrait |

The renderer draws extra scenery on supported maps and scales both axes equally. Fractional nearest-neighbour scaling fits the viewport. Choose Adaptive to follow the window within the supported range. Legacy stretch settings are ignored.

## How the second view works

On the Japanese SLPS-01787 disc, the routine at `0x80026b50` reads a pointer from `0x800aa8b0`. On the maps examined, `0x8013d628` holds nine block IDs, slot indices at +10, camera coordinates at +20 and +22, and block data at +24. Each 160 × 128 block contains 40,960 bytes in 16-column strips. The pointer at `0x800aa8b4` identifies a header containing the type, column count and row count. The observed map origin is (cx − 159, cy − 128). GP0 A0 transfers at `0x800772f4` form 38 or 57 strips.

[The panorama renderer](../src/runtime/gpu/panorama.inc) mirrors both display pages. When a block is missing, an isolated copy of the game state runs the recompiled decoder at `0x8002743c` with DMA interrupts. A cache stores up to twelve blocks by compressed content. The renderer reads original textures and palettes, widens the clipping bounds and omits the four verified CRT overscan masks on reconstructed maps. The original output is unchanged in Classic mode.

Before displaying a wide frame, the renderer compares the central 289 × 210 region against the original page word for word. The left and right bounds are calculated independently so reaching one edge does not hide scenery on the other side. Full-width solid overlays and the observed 290 × 217 battle dimmer are extended on the mirror.

For widths above 320 the output stays the same size even when reconstruction is unavailable, e.g. during a page change or save restore. The renderer returns 1 for verified scenery and 2 for an intact 320 × 240 frame centered in the same output. Missing columns get a muted gradient sampled from the current picture. This is decorative fill only. It cannot show additional objects or remove black bands encoded in fixed artwork. No previous scene is reused. The player can select Original 4:3 to bypass the mirror and fill.

In portrait, the camera stays fixed. The two extra bands above and below the original 240 lines occupy unused columns of the mirror while it renders. The game submits field characters in pieces as textured polygons (GP0 `2C`–`2F`), including their shadows, even when the whole character is off screen. The mirror replays those polygons and textured rectangles in draw order with the same texture pages, palettes and blending. The original clipping and overscan checks still apply to the center. Outside the map, the view fades to a sampled color.

The game still controls collisions, events, AI and sprite submission. A sprite culled before submission may appear late. Only background blocks are loaded beyond the original map cache. Full-screen fades and untextured overlays can still stop at the original top and bottom edges.

## Observed behavior in Windows tests

| Scene | Result |
| --- | --- |
| Street and sewer | Additional scenery beyond the resident map blocks |
| Walking left for 150 frames | 148 wide frames in Japanese and 147 in English, including startup time |
| Street battle | HUD stays in the center while the background expands |
| Dialogue and street menu | Original dimensions and central placement |
| Map-based introduction | The dimming overlay spans the wider frame |
| Title | Original pixels centered with decorative side fill |
| Battle flash | Dimmer covers the expanded map |
| Full-motion video | The diagnostic route skips the movie. Playback remains unverified. |

The development tests compared game state, PCM audio and disc position across aspect ratios. The private replay fixtures and captures are excluded from the public kit. Coverage of the full campaign and all camera transitions remains incomplete.

## Technical references

The [psxrecomp widescreen guide](https://github.com/RetroPortingToolKit/psxrecomp/blob/master/docs/WIDESCREEN.md) and [clipping scanner](https://github.com/RetroPortingToolKit/psxrecomp/blob/HEAD/recompiler/src/widescreen_scan.cpp) informed the separation of display and game state. The London-specific addresses came from local disc analysis.

- [Tomba game.toml](https://github.com/mstan/TombaRecomp/blob/HEAD/game.toml) and [tomba_widescreen_camera.h](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_camera.h), [tomba_widescreen_hud.h](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_hud.h), [tomba_widescreen_residency.c](https://github.com/mstan/TombaRecomp/blob/HEAD/src/mods/tomba_widescreen_residency.c) — camera, HUD and map residency
- [Tomba2 game.toml](https://github.com/mstan/Tomba2Recomp/blob/HEAD/game.toml) and [tomba2_widescreen_plugin.c](https://github.com/mstan/Tomba2Recomp/blob/HEAD/src/mods/tomba2_widescreen_plugin.c) — 3D projection and clipping
- [ApeEscape game.toml](https://github.com/mstan/ApeEscapeRecomp/blob/HEAD/game.toml) and [ape_widescreen_plugin.c](https://github.com/mstan/ApeEscapeRecomp/blob/HEAD/src/mods/ape_widescreen_plugin.c) — adaptive projection and backgrounds
- [MegaManX4 game.toml](https://github.com/mstan/MegaManX4Recomp/blob/HEAD/game.toml) and [mmx4_widescreen_plugin.c](https://github.com/mstan/MegaManX4Recomp/blob/HEAD/src/mods/mmx4_widescreen_plugin.c) — 2D terrain and camera bounds
- [MegaManX5 game.toml](https://github.com/mstan/MegaManX5Recomp/blob/HEAD/game.toml) and [mmx5_widescreen_plugin.c](https://github.com/mstan/MegaManX5Recomp/blob/HEAD/src/mods/mmx5_widescreen_plugin.c) — map block retention and temporary drawing data
- [MegaManX6 game.toml](https://github.com/mstan/MegaManX6Recomp/blob/HEAD/game.toml) and [mmx6_widescreen_plugin.c](https://github.com/mstan/MegaManX6Recomp/blob/HEAD/src/mods/mmx6_widescreen_plugin.c) — negative camera coordinates and entity lifetime
