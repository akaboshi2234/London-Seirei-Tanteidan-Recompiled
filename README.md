# London Seirei Tanteidan Recompiled

A fan-made PC port of the Japanese PlayStation RPG *London Seirei Tanteidan*, running natively on Windows and Linux. The game itself isn't included: you bring your own copy of the Japanese disc (SLPS-01787) and the launcher builds everything from it on your machine.

**[Download v0.6.0 — Windows and Linux](https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.6.0)**

## Screenshots

![Launcher](docs/screenshots/launcher-pt-br.png)

*Launcher — Portuguese (Brazil) menu.*

![Gameplay in widescreen](docs/screenshots/gameplay-widescreen-pt-br.png)

*Game screen in 16:9 widescreen, with the Portuguese narration.*

## How to play

**Windows**
1. Download the ZIP and extract it to a short, writable folder (for example `C:\LondonRecompiled`).
2. Open `LondonRecompiled.exe` and pick your Japanese disc: a `.bin` or a `.chd`.
3. The first run prepares the game and builds it locally — usually less than a minute on a typical PC. When the launcher opens, choose your language and press Play.

**Linux**
1. Download the `.tar.gz` and extract it. Starting with v0.4.2, Linux packages target **x86-64 with glibc 2.35 or newer** and include SDL3. The package also includes the full launcher source and `scripts/build-launcher-linux.sh` if you prefer to build it yourself.
2. Run `LondonRecompiled` (double-click it in the file manager, or run it from a terminal).
3. Pick your `.bin` or `.chd` the same way. A C++ compiler (`g++` or `clang++`) is needed for the local build. `.chd` works out of the box — the setup reads the image itself, no extra tools.

No game files are bundled. Your disc you keep; everything generated stays in the `recompdata` folder next to the launcher.

## Upgrading

- Replace the launcher files (or extract the new version into a new folder) and keep your existing `recompdata/profile` folder.
- Saves, settings, controls and the memory card are never deleted. If an update needs to rebuild the generated game files, the launcher shows a clear warning and asks for your original BIN or CHD again; only `recompdata/runtime-v3` is recreated.
- Game modules from older versions keep working when possible. Modules report their version (module API version) and the launcher only calls newer functions when the module supports them.
- Save slots, the automatic slot, `launcher.json` settings and the memory card format are versioned and migrated automatically.
- See the [Linux guide](docs/LINUX.md#upgrading-and-version-compatibility) for details and for rebuilding the launcher from the full source included in the Linux package.

## Disk space

Measured on a clean Linux setup; Windows prepares the same game files. `recompdata/runtime-v3` holds the extracted disc image (original.iso), the generated code and data (generated/) and the compiled modules; `recompdata/music-v1` holds the music library; `recompdata/profile` holds settings and saves (a few KB before your first save). Your original BIN or CHD stays where you keep it, outside the game folder (the BIN is 261 MB; a CHD is about 126 MB).

- **Download:** about **6.4 MB** (Linux, includes the full launcher source) / **90 MB** (Windows ZIP, includes the Zig compiler)
- **Installed after the game is recompiled:** about **488 MB** in `recompdata` — extracted disc image (**227 MB**), generated code and data (**241 MB**), compiled modules (**15 MB**) and the music library (**4.4 MB**); profile and saves stay under 1 MB. The extracted launcher folder is about 19 MB on Linux and about 345 MB on Windows (mostly the bundled Zig compiler and standard library).
- **Temporary peak during the first setup:** about **541 MB** in total on disk. The `setup-*` working folder grows to about **483 MB** and is then renamed to `runtime-v3` (it is not kept as a second copy); the C++ compiler adds about **58 MB** of temporary files and the English patch download about **38 MB** while setup runs. Add the extracted launcher folder and allow about **1 GB** free so the first run has room.

## Features

- **Autosave:** saves automatically when you change area and after every battle, in a dedicated automatic slot. It is read-only: manual saves cannot overwrite it, but you can load from it. Slots 1–6 are for manual saves.
- **Retomar (Resume):** when the profile has saved progress (automatic save, campaign backup, manual slot or memory card), the home page shows a highlighted **Retomar** button that loads the most recent valid save. Without saves it stays hidden and **Jogar** starts a new game. See [Resume button](docs/RESUME.md).
- **Memory card saves:** the game's own Save/Load menu writes to a PS1 memory card image (`.mcd`/`.mcr`) in your profile. On the Saved games page you can switch the memory card mode on or off, create/format the card, and import or export `.mcr`/`.mcd` files. The automatic slot and manual saves 1–6 keep working alongside it.
- **Chapter replay:** every chapter you finish becomes available in the Chapters list, starting the Prologue and Chapters 1–19; replaying a chapter puts you back at the state you had at the start of it without touching your main campaign.
- **Rewind and fast-forward:** hold **F2 / L2** to rewind a few seconds, hold **F3 / R2** for 2× speed. Both can be remapped.
- **Battle speed:** Settings → Gameplay offers Normal, 2×, 4× and Instant for battles, plus autobattle. Only battle logic and animations speed up; music and sound effects keep their normal speed and pitch.
- **60 fps smooth motion (optional):** Settings → Display turns on 60 pictures per second for scrolling and pans, with in-between frames between the game's original 30 Hz pictures. Game logic, music, saves and widescreen stay untouched; off by default.
- **Music player:** after setup the launcher extracts the soundtrack from your own disc and plays it as a playlist, with credits to the composers (Yukinori Kikuchi and Yuji Ogawa). Track titles aren't in the disc data, so tracks are numbered. Any track, or the whole set, can be saved as WAV into a folder you pick from the Music page.
- **Display presets:** Classic (4:3, original balance), Modern (2× XP, half the random encounters, auto widescreen on maps that support it) or Custom.
- **Controls:** the launcher detects whether you're on keyboard, PlayStation, Xbox or Nintendo gamepad and keeps a separate layout for each; remapping shows the exact key or button you pressed.
- **Languages:** launcher in 10 languages; game in Japanese and English; experimental Brazilian Portuguese translation made with AI (choose *Português (Brasil)* — about 99% of the game's text: menus, items, skills and battles are in Portuguese; credits and a few small screens are still in English).

## Quick controls

| Action | Keyboard | Gamepad |
| --- | --- | --- |
| Start from the title screen | Enter, then Down, then Z | — |
| Back to the launcher | Esc | Guide |
| Rewind (hold) | F2 | L2 |
| Fast-forward (hold) | F3 | R2 |
| Save / load first slot | F5 / F9 | — |
| Fullscreen | F11 | — |

## More

- [Linux guide](docs/LINUX.md) · [Guia de Londres](docs/GUIA-LONDRES.md) · [Gameplay settings](docs/GAMEPLAY.md) · [Resume button](docs/RESUME.md) · [60 fps motion](docs/60FPS.md) · [Music player](docs/MUSIC.md) · [Screens/widescreen](docs/WIDESCREEN.md) · [Setup speed](docs/SETUP-SPEED.md)
- [Credits](CREDITS.md) · [License](LICENSE)

When reporting an issue, say which OS you're on, the game language, the scene and what you did. Keep your disc image, saves and generated files private — they are yours.
