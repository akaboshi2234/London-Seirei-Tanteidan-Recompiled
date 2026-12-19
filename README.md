# London Seirei Tanteidan Recompiled

An experimental static recompilation of the Japanese PlayStation game *London Seirei Tanteidan*. The build tools turn code from your own disc into native Windows modules.

**Active platform: Windows 10 and 11 (x64).** Linux and Android development and testing are on hold. Their source files remain in the repository.

[Download the v0.1 build kit](https://github.com/thiagorowvy-pixel/London-Seirei-Tanteidan-Recompiled/releases/download/v0.1/London-Seirei-Tanteidan-Recompiled-v0.1.zip) · [Release notes](https://github.com/thiagorowvy-pixel/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.1) · [Credits](CREDITS.md)

The download contains a **local build kit**. You need your own disc image and a C++ toolchain. The kit includes no game, BIOS, precompiled game modules or saves. The full campaign has yet to be verified.

## What you need

- Windows 10 or 11 x64 with several GB of free disk space.
- Visual Studio Build Tools with the x64 C++ tools and Windows SDK.
- CMake 3.22 or later and Ninja, both available on your PATH. Python is unnecessary.
- An unmodified BIN from the Japanese **SLPS-01787** BIN/CUE set. The English patch requires raw sectors. A converted 2048-byte-sector ISO will fail this step.

| Disc check | Expected value |
| --- | --- |
| BIN size | 273,721,056 bytes |
| SHA-256 | `c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f` |

To verify your copy in PowerShell, run `Get-FileHash "C:\Discs\Japan.bin" -Algorithm SHA256` with the path to your BIN.

## Build and play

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

Back up the entire `%LOCALAPPDATA%\LondonRecompiled\SLPS01787` folder, including `profile.key`. The public kit does not include the Brazilian Portuguese dialogue demo.

| Action | Default keys |
| --- | --- |
| Start from the title screen | Enter, then Down, then Z |
| Return to the launcher | Esc |
| Save / load the first slot | F5 / F9 |
| Save / load the backup slot | F6 / F10 |
| Toggle fullscreen | F11 |

Use **Controls** to remap the keyboard or gamepad. The labels follow the PlayStation button layout.

## Display settings

- **Classic** keeps the original 4:3 framing.
- **Modern** automatically expands compatible maps to fit the window, up to 21:9. [Experimental widescreen details](docs/WIDESCREEN.md)
- **Custom** restores your last manual picture settings.

All modes use integer scaling when the native image fits. This can leave black borders. Under **Settings → Display**, choose an aspect ratio, adjust the optional CRT effect or set a custom window size. Changing the preset leaves audio, controls, languages and saves intact.

## Testing and reporting issues

Run the executable with `--smoke` to check the launcher or `--verify` to check replay and save restoration. Both use a separate test profile. When reporting an issue, include the Windows version, game language, scene and steps to reproduce it.

Keep your disc image, profile keys, saves, locally generated code and the entire `build-fast` folder private. See [LICENSE](LICENSE) and [third-party credits](CREDITS.md).
