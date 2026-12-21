# London Seirei Tanteidan Recompiled

A fan-made native port of the Japanese PlayStation game *London Seirei Tanteidan*. The game itself is not included: you bring your own copy of the Japanese disc (SLPS-01787), and the tools build native modules from it on your machine. It works on Windows 10/11 (x64) and on Linux.

The v0.4.1 portable packages accept **BIN** and **CHD** on Windows and Linux. Only CHD requires an extra tool. Install MAME's `chdman` on PATH, place `chdman.exe` or `chdman` in `tools` beside the launcher, or set `RECOMPLAUNCHER_CHDMAN` to its path. Choose the CHD in the dialog or use `--prepare --game "Japan.chd"`. Setup checks the extracted BIN against the size and SHA-256 below and reuses the prepared game on later launches.

See the [Linux guide](docs/LINUX.md) for portable and source builds. Android work is on hold for now.

[Download v0.4.1 (Windows and Linux)](https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v0.4.1) · [Linux guide](docs/LINUX.md) · [Credits](CREDITS.md)


## What's new in v0.4.1

- Select a CHD directly in either portable launcher with `chdman` installed.
- Navigate menus with a gamepad from startup and after switching pages.
- The localized chapter list starts with the Prologue, followed by Chapters 1–19.
- The launcher dial shows the correct detective sprite even with a saved party.
- Brazilian Portuguese no longer rescans all dialogue every frame, fixing the slowdown on Windows and Linux.

## Launcher features

- Hold F2 to rewind up to about six seconds or F3 to run at twice normal speed. Release to resume with audio. Rewind uses up to about 235 MiB of RAM and never rolls back files on disk.
- The home screen shows artwork from your latest valid save. Menus show your active party. The launcher reads these images locally from your Japanese disc.
- Open Shortcuts for the key list. Under Settings → Debugging, optional party immortality leaves allies at 1 HP after lethal damage. It is off by default. Disable it for normal play or scripted defeats.

**Upgrading from v0.2:** back up recompdata/profile and keep it with the new installation. Select your original BIN again to build the updated runtime-v3 modules. Keep your old installation until you have checked your saves. The Brazilian Portuguese game translation remains incomplete; the launcher shows its current coverage, and the portable packages include it as an experimental option.

## Play v0.4.1

1. Extract the entire ZIP to a short writable path on Windows 10 or 11 x64. Allow several GB of free space.
2. Open **LondonRecompiled.exe** and select your clean Japanese **SLPS-01787** BIN or CHD. The first run opens a preparation window, checks the disc, downloads the [Cabal Translations English patch](https://github.com/bigbanana23/london-seirei-tanteidan/releases/tag/1.2.2) and builds both editions locally. Keep the window open during setup. This can take several minutes.
3. Open the same executable to play again. The title screen opens directly when started through RecompLauncher Easy Setup. Press Esc for settings.

No system compiler, Python, BIOS or administrator privileges are required for the portable ZIP. For offline setup place Cabal v1.2.2 next to the executable as `english.xdelta`. The original game and translation patch are not bundled. See [portable setup](PORTABLE.md).

**Upgrading from v0.1:** Back up your old profile first. Automatic migration is not included. With the game closed, copy the contents of `%LOCALAPPDATA%\LondonRecompiled\SLPS01787` including profile keys into an empty `recompdata/profile` in the new installation. Keep the original backup. The full campaign and all existing saves have not been verified.

| Disc check | Expected value |
| --- | --- |
| BIN size | 273,721,056 bytes |
| SHA-256 | `c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f` |

To verify your copy in PowerShell, run `Get-FileHash "C:\Discs\Japan.bin" -Algorithm SHA256` with the path to your BIN.

## Optional source builds

The following steps are only for developers building the source checkout. Install Visual Studio Build Tools with the x64 C++ tools, Windows SDK, CMake 3.22+ and Ninja. For the portable launcher, run these commands in an x64 Developer PowerShell. Packaging uses Python and the official Zig 0.13.0 Windows archive (`zig-windows-x86_64-0.13.0.zip`) extracted locally; the Zig path must contain zig.exe, LICENSE, README.md and lib. Add `--allow-experimental-translation` to bundle `translations/pt-BR`, otherwise the packager refuses non-empty translations. `SDL3.dll` is read from `vendor/SDL3/lib/x64` and checked by SHA-256.

```powershell
cmake -S . -B build-portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DLONDON_PORTABLE=ON
cmake --build build-portable
python scripts/package-portable.py --zig C:/tools/ziglang --allow-experimental-translation
```

### Automated Windows package (GitHub Actions)

`.github/workflows/windows-package.yml` builds the Windows ZIP on `windows-latest` with MSVC and Ninja. It runs on pushes to `main` and `linux-port`, on `v*` tags and on manual `workflow_dispatch`. The job configures with `-DLONDON_PORTABLE=ON`, compiles the launcher, downloads the official Zig 0.13.0 Windows archive and verifies its SHA-256, takes `SDL3.dll` from `vendor/SDL3`, runs `scripts/package-portable.py --allow-experimental-translation`, smoke-tests the packaged executable and uploads `London-Recompiled-v0.3-Windows-x64.zip` as the **London-Recompiled-v0.3-Windows-x64** workflow artifact (Actions → run → Artifacts). The ZIP contains the `translations/pt-BR` files of the commit that was built. Pushing a `v*` tag also attaches the ZIP to that GitHub release with `gh release upload --clobber`; create the release first. To publish by hand, open the workflow in the Actions tab, choose **Run workflow**, pick the branch and enter the release tag (for example `v0.3`) in `attach_tag`: the run rebuilds from that branch and replaces the asset on that release. Without a tag only the workflow artifact is produced. To ship updated sources, push the commit and either download the artifact or run the workflow with `attach_tag`.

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

Back up `recompdata/profile` for portable installs, including all profile keys. The v0.4.1 release packages include an experimental Brazilian Portuguese translation; pick Português (Brasil) in the launcher. The launcher shows the current game-text coverage from the installed package and per-category detail on the Language page (8,007 of 13,915 text IDs in this build). Menus, items and images are still in progress. Linux adds rewind and F2/F3 speed controls; both platforms get the launcher music player.

| Action | Default keys |
| --- | --- |
| Start from the title screen | Enter, then Down, then Z |
| Return to the launcher | Esc |
| Rewind (hold, about six seconds of history) | F2 |
| Fast-forward (hold, 2×) | F3 |
| Save / load the first slot | F5 / F9 |
| Save / load the backup slot | F6 / F10 |
| Toggle fullscreen | F11 |

Use **Controls** to remap the keyboard or a gamepad. The launcher detects which device you are using (keyboard, or a PlayStation, Xbox, Nintendo or other gamepad family) and keeps a separate saved layout and dead zone for each one. Each row shows the key or button assigned for the active device, and capture feedback names the detected input (for example `Key Z` or `Button A (Xbox)`).

## Display settings

- **Classic** keeps 4:3 framing, normal experience and the original encounter rate.
- **Modern** sets 2x XP and 50% random encounters and automatically expands compatible maps to fit the window, up to 21:9. [Experimental widescreen details](docs/WIDESCREEN.md)
- **Custom** restores your last manual display and gameplay settings.

Widescreen uses decorative side fill for fixed scenes. [Gameplay settings](docs/GAMEPLAY.md) let you change XP and random encounters independently. Under **Settings → Display**, choose an aspect ratio, adjust the optional CRT effect or set a custom window size. Changing the preset leaves audio, controls, languages and saves intact.

## Testing and reporting issues

Run the executable with `--smoke` to check the launcher or `--verify` to check replay and save restoration. Both use a separate test profile. Smoke also exercises virtual gamepads, hotplug detection and separate keyboard, PlayStation, Xbox and Nintendo presets. When reporting an issue, say which OS (and version) you are on, plus the game language, scene and steps to reproduce it.

Keep your disc image, profile keys, saves, locally generated code and the entire `build-fast` folder private. See [LICENSE](LICENSE) and [third-party credits](CREDITS.md).
