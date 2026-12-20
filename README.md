# London Seirei Tanteidan Recompiled

A fan-made native port of the Japanese PlayStation game *London Seirei Tanteidan*. The game itself is not included: you bring your own copy of the Japanese disc (SLPS-01787), and the tools build native modules from it on your machine. It works on Windows 10/11 (x64) and on Linux.

On Windows, grab the release below, pick your BIN once, and play. On Linux, there is a [portable launcher and source build](docs/LINUX.md) that take a BIN or CHD image and ship no game files either. Android work is on hold for now.

[Download v0.3 (Windows and Linux)](https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.3) · [Linux guide](docs/LINUX.md) · [Credits](CREDITS.md)


## What's new in v0.3

- Hold F2 to rewind up to about six seconds or F3 to run at twice normal speed. Release to resume with audio. Rewind uses up to about 235 MiB of RAM and never rolls back files on disk.
- The home screen shows artwork from your latest valid save. Menus show your active party. The launcher reads these images locally from your Japanese disc.
- Open Shortcuts for the key list. Under Settings → Debugging, optional party immortality leaves allies at 1 HP after lethal damage. It is off by default. Disable it for normal play or scripted defeats.

**Upgrading from v0.2:** back up recompdata/profile and keep it with the new installation. Select your original BIN again to build the updated runtime-v3 modules. Keep your old installation until you have checked your saves. The Brazilian Portuguese game translation remains incomplete and is excluded from this release.

## Play v0.3

1. Extract the entire ZIP to a short writable path on Windows 10 or 11 x64. Allow several GB of free space.
2. Open **LondonRecompiled.exe** and select your clean Japanese **SLPS-01787** BIN. The first run checks the disc, downloads the [Cabal Translations English patch](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2) and builds both editions locally. Leave the console open. This can take several minutes.
3. Open the same executable to play again. The title screen opens directly when started through RecompLauncher Easy Setup. Press Esc for settings.

No system compiler, Python, BIOS or administrator privileges are required for the portable ZIP. For offline setup place Cabal v1.2.2 next to the executable as `english.xdelta`. The original game and translation patch are not bundled. See [portable setup](PORTABLE.md).

**Upgrading from v0.1:** Back up your old profile first. Automatic migration is not included. With the game closed, copy the contents of `%LOCALAPPDATA%\LondonRecompiled\SLPS01787` including profile keys into an empty `recompdata/profile` in the new installation. Keep the original backup. The full campaign and all existing saves have not been verified.

| Disc check | Expected value |
| --- | --- |
| BIN size | 273,721,056 bytes |
| SHA-256 | `c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f` |

To verify your copy in PowerShell, run `Get-FileHash "C:\Discs\Japan.bin" -Algorithm SHA256` with the path to your BIN.

## Optional source builds

The following steps are only for developers building the source checkout. Install Visual Studio Build Tools with the x64 C++ tools, Windows SDK, CMake 3.22+ and Ninja. For the portable launcher, run these commands in an x64 Developer PowerShell. Packaging uses Python and the Windows x64 ziglang 0.13.0 wheel extracted locally. The Zig path must contain zig.exe, LICENSE, README.md and lib.

```powershell
cmake -S . -B build-portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON
cmake --build build-portable
python scripts/package-portable.py --zig C:/tools/ziglang
```

### Manual local game build

1. Extract the kit into a writable folder.
2. Drag your BIN onto **Build.cmd**. The script prepares both game editions, builds the launcher and opens it. Keep the console open until the build finishes.
3. If prompted to import the game, choose **Use local disc**.
4. For later sessions, open `build-fast\windows\play\LondonRecompiled.exe`. Keep the entire `play` folder together.

CMake downloads the [English patch v1.2.2 by Cabal Translations](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2). For an offline build, put the patch next to `Build.cmd` and name it `english.xdelta`.

<details>
<summary>Build from an x64 Developer PowerShell instead</summary>

Run these commands from the extracted folder, replacing the example path.

```powershell
cmake -S . -B build-fast/windows -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release "-DBIN=C:/Discs/Japan.bin"
cmake --build build-fast/windows --parallel 4
.\build-fast\windows\play\LondonRecompiled.exe
```

</details>

## Language and saves

The launcher supports ten languages and follows your system language by default. The game starts in English unless Japanese is your primary system language. Choose **Language → Game language** to override this. The English and Japanese editions share save slots. A language change can take effect at the next area transition.

Back up `recompdata/profile` for portable installs, including all profile keys. The v0.3 release packages include an experimental Brazilian Portuguese dialogue translation (about 75% of the lines); pick Português (Brasil) in the launcher. Menus and the remaining lines are still in progress.

| Action | Default keys |
| --- | --- |
| Start from the title screen | Enter, then Down, then Z |
| Return to the launcher | Esc |
| Rewind (hold, about six seconds of history) | F2 |
| Fast-forward (hold, 2×) | F3 |
| Save / load the first slot | F5 / F9 |
| Save / load the backup slot | F6 / F10 |
| Toggle fullscreen | F11 |

Use **Controls** to remap the keyboard or gamepad. The labels follow the PlayStation button layout.

## Display settings

- **Classic** keeps 4:3 framing, normal experience and the original encounter rate.
- **Modern** sets 2x XP and 50% random encounters and automatically expands compatible maps to fit the window, up to 21:9. [Experimental widescreen details](docs/WIDESCREEN.md)
- **Custom** restores your last manual display and gameplay settings.

Widescreen uses decorative side fill for fixed scenes. [Gameplay settings](docs/GAMEPLAY.md) let you change XP and random encounters independently. Under **Settings → Display**, choose an aspect ratio, adjust the optional CRT effect or set a custom window size. Changing the preset leaves audio, controls, languages and saves intact.

## Testing and reporting issues

Run the executable with `--smoke` to check the launcher or `--verify` to check replay and save restoration. Both use a separate test profile. When reporting an issue, say which OS (and version) you are on, plus the game language, scene and steps to reproduce it.

Keep your disc image, profile keys, saves, locally generated code and the entire `build-fast` folder private. See [LICENSE](LICENSE) and [third-party credits](CREDITS.md).
