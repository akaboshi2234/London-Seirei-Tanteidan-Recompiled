# London Seirei Tanteidan Recompiled

A fan-made PC port of the Japanese PlayStation RPG *London Seirei Tanteidan*, running natively on Windows and Linux. The game itself isn't included: you bring your own copy of the Japanese disc (SLPS-01787) and the launcher builds everything from it on your machine.

**[Download v0.4.2 — Windows and Linux](https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.4.2)**

## How to play

**Windows**
1. Download the ZIP and extract it to a writable folder (keep the folder name short).
2. Open `LondonRecompiled.exe` and pick your Japanese disc: a `.bin` or a `.chd`.
3. The first run prepares the game and builds it locally — this takes a few minutes. When the launcher opens, choose your language and press Play.

**Linux**
1. Download the `.tar.gz` and extract it. Starting with v0.4.2, Linux packages target **x86-64 with glibc 2.35 or newer** and include SDL3.
2. Run `LondonRecompiled` (double-click it in the file manager, or run it from a terminal).
3. Pick your `.bin` or `.chd` the same way. A C++ compiler (`g++` or `clang++`) is needed for the local build. For `.chd`, install `chdman` (`mame-tools`).

No game files are bundled. Your disc you keep; everything generated stays in the `recompdata` folder next to the launcher. Upgrading? Back up `recompdata/profile` first.

## Disk space

- **Download:** ~1.9 MB (Linux) / ~89 MB (Windows)
- **Installed after the game is recompiled:** about **490 MB** — the extracted disc image (228 MB), generated code and data (241 MB), compiled modules (~15 MB) and the music library (~4.5 MB)
- **Free space during the first setup:** allow about **1 GB** — setup uses a temporary folder (~240 MB) that is deleted at the end
- Your original BIN or CHD (~262 MB for a BIN) stays where you keep it, outside the game folder

## Features

- **Autosave:** saves automatically when you change area and after every battle, in a dedicated automatic slot. It is read-only: manual saves cannot overwrite it, but you can load from it. Slots 1–6 are for manual saves.
- **Memory card saves:** the game's own Save/Load menu writes to a PS1 memory card image (`.mcd`/`.mcr`) in your profile. On the Saved games page you can switch the memory card mode on or off, create/format the card, and import or export `.mcr`/`.mcd` files. The automatic slot and manual saves 1–6 keep working alongside it.
- **Chapter replay:** every chapter you finish becomes available in the Chapters list, starting the Prologue and Chapters 1–19; replaying a chapter puts you back at the state you had at the start of it without touching your main campaign.
- **Rewind and fast-forward:** hold **F2 / L2** to rewind a few seconds, hold **F3 / R2** for 2× speed. Both can be remapped.
- **Music player:** after setup the launcher extracts the soundtrack from your own disc and plays it as a playlist, with credits to the composers (Yukinori Kikuchi and Yuji Ogawa). Track titles aren't in the disc data, so tracks are numbered.
- **Detective's guide:** an original guide inside the launcher — walkthrough for the Prologue and Chapters 1–19 with spoiler control, a lost-items checklist that saves your progress, and a hand-drawn vector map of London with connections, points of interest, zoom and pan. Written from the game itself, available in the launcher's 10 languages.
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

- [Linux guide](docs/LINUX.md) · [Gameplay settings](docs/GAMEPLAY.md) · [Music player](docs/MUSIC.md) · [Screens/widescreen](docs/WIDESCREEN.md) · [Detective's guide](docs/guide/README.md)
- [Credits](CREDITS.md) · [License](LICENSE)

When reporting an issue, say which OS you're on, the game language, the scene and what you did. Keep your disc image, saves and generated files private — they are yours.
