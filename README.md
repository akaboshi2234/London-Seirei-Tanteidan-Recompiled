# London Seirei Tanteidan Recompiled

A fan-made PC port of the Japanese PlayStation RPG *London Seirei Tanteidan*, running natively on Windows and Linux. The game itself isn't included: you bring your own copy of the Japanese disc (SLPS-01787) and the launcher builds everything from it on your machine.

**[Download v0.4.2 — Windows and Linux](https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.4.2)**

## How to play

**Windows**
1. Download the ZIP and extract it to a writable folder (keep the folder name short).
2. Open `LondonRecompiled.exe` and pick your Japanese disc: a `.bin` or a `.chd`.
3. The first run prepares the game and builds it locally — this takes a few minutes. When the launcher opens, choose your language and press Play.

**Linux**
1. Download the `.tar.gz` and extract it. Starting with v0.4.2, Linux packages target **x86-64 with glibc 2.35 or newer** and include SDL3. The package also includes the full launcher source and `scripts/build-launcher-linux.sh` if you prefer to build it yourself.
2. Run `LondonRecompiled` (double-click it in the file manager, or run it from a terminal).
3. Pick your `.bin` or `.chd` the same way. A C++ compiler (`g++` or `clang++`) is needed for the local build. For `.chd`, install `chdman` (`mame-tools`).

No game files are bundled. Your disc you keep; everything generated stays in the `recompdata` folder next to the launcher. Upgrading? Keep your `recompdata/profile` folder — saves, settings and controls are preserved.

## Upgrading

- Replace the launcher files (or extract the new version into a new folder) and keep your existing `recompdata/profile` folder.
- Saves and settings are never deleted. If an update needs to rebuild the generated game files, the launcher shows a clear warning and asks for your original BIN or CHD again; only `recompdata/runtime-v3` is recreated.
- Game modules from older versions keep working when possible. See the [Linux guide](docs/LINUX.md#upgrading-and-version-compatibility) for details and for rebuilding the launcher from the full source included in the Linux package.

## Disk space

Measured on a clean Linux setup; Windows prepares the same files.

- **Download:** about **5.0 MB** (Linux, includes the full launcher source) / **83 MB** (Windows ZIP, includes the Zig compiler)
- **Installed after the game is recompiled:** about **488 MB** in `recompdata` — extracted disc image (**227 MB**), generated code and data (**241 MB**), compiled modules (**15 MB**) and the music library (**4.4 MB**). Profile and saves stay under 1 MB (a few KB before your first save). The extracted launcher folder is about 16 MB on Linux and about 300 MB on Windows (mostly the bundled Zig compiler and standard library).
- **Temporary peak during the first setup:** about **541 MB** in total on disk. The `setup-*` working folder grows to about **483 MB** and is then renamed to `runtime-v3` (it is not kept as a second copy); the C++ compiler adds about **58 MB** of temporary files and the English patch download about **38 MB** while setup runs. Add the extracted launcher folder and allow about **1 GB** free so the first run has room.
- Your original BIN or CHD stays where you keep it, outside the game folder (the BIN is 261 MB; a CHD is about 126 MB).

## Features

- **Autosave:** saves automatically when you change area and after every battle, in the first slot; the other slots are for manual saves.
- **Chapter replay:** every chapter you finish becomes available in the Chapters list, starting the Prologue and Chapters 1–19; replaying a chapter puts you back at the state you had at the start of it without touching your main campaign.
- **Rewind and fast-forward:** hold **F2 / L2** to rewind a few seconds, hold **F3 / R2** for 2× speed. Both can be remapped.
- **Music player:** after setup the launcher extracts the soundtrack from your own disc and plays it as a playlist, with credits to the composers (Yukinori Kikuchi and Yuji Ogawa). Track titles aren't in the disc data, so tracks are numbered.
- **Display presets:** Classic (4:3, original balance), Modern (2× XP, half the random encounters, auto widescreen on maps that support it) or Custom.
- **Controls:** the launcher detects whether you're on keyboard, PlayStation, Xbox or Nintendo gamepad and keeps a separate layout for each; remapping shows the exact key or button you pressed.
- **Languages:** launcher in 10 languages; game in Japanese and English; experimental Brazilian Portuguese translation (choose *Português (Brasil)* — 6,020 of 8,061 dialogue lines so far, menus in progress).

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

- [Linux guide](docs/LINUX.md) · [Gameplay settings](docs/GAMEPLAY.md) · [Music player](docs/MUSIC.md) · [Screens/widescreen](docs/WIDESCREEN.md) · [Detective's guide data](docs/guide/README.md)
- [Credits](CREDITS.md) · [License](LICENSE)

When reporting an issue, say which OS you're on, the game language, the scene and what you did. Keep your disc image, saves and generated files private — they are yours.
