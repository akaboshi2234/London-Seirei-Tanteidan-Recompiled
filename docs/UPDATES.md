# Update checker

The launcher can check GitHub Releases for a newer version. The option is in
Settings → Updates ("Check for updates") and is **opt-in, off by default**.
While it is off, the launcher makes no network request at startup or anywhere
else. The preference is stored as `checkUpdates` in the launcher config
(`launcher.json`); a missing key, a non-boolean value or an unreadable file is
treated as off, and the launcher still starts normally.

## What it does

When enabled, a background check runs when the launcher starts and whenever the
option is turned on. It asks the GitHub API for:

`https://api.github.com/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/latest`

with `Accept: application/vnd.github+json` and a
`User-Agent: LondonRecompiled/<version>` header. If the latest release is not a
launcher version (for example a music pack tag), it falls back to
`https://api.github.com/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases?per_page=20`
and keeps the highest valid stable version newer than the local launcher
version (`APP_VERSION`).

When a newer release is found, Settings → Updates shows the version and an
**Open release** button, and the home page shows a discreet clickable notice.
Clicking opens the release page in the default browser (`SDL_OpenURL`). The
checker **never downloads, installs or extracts anything** — it only opens the
release web page, and only when the URL starts with
`https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/`.

## Version rule

- Version comparisons use strict semver: `major.minor.patch` with optional `v`
  or `V` prefix and optional build metadata. Numeric components and numeric
  prerelease identifiers have no sign and no leading zeros.
- Draft releases, prereleases (flagged or by tag, e.g. `v0.7.0-rc.1`) and
  malformed tags are ignored; a malformed response never crashes the launcher.
- An update is reported only when the remote version is **strictly greater**
  than the local version. Equal or older means "up to date".
- A release is accepted only when its `html_url` is exactly the release page for
  its tag in this repository; anything else is rejected.

## Failure and timeouts

- The check runs off the UI thread; at most one request is in flight. The UI
  never blocks waiting for the network.
- Turning the option off discards any pending result immediately and signals
  the transport to abort where supported (Linux curl progress/write callbacks);
  on the other platforms an in-flight request ends at its short timeout and its
  result is ignored because the check generation changed.
- Network/DNS/TLS errors, HTTP status other than 200, timeouts, responses over
  1 MB and malformed JSON are silent failures: no blocking dialog, the launcher
  keeps working, and the Updates tab shows only the short localized error.
  The home notice appears only after a finished check finds a newer release.
- Requests use HTTPS only and do not follow redirects. Linux: 3 s connect and
  5 s total timeout. Windows (WinHTTP): 3 s resolve/connect and 5 s
  send/receive timeouts, plus a 5 s read deadline. Android: 3 s connect and 5 s
  read timeout. Exiting never waits for an in-flight request.

## Implementation

- `src/launcher/update_check.hpp` / `update_check.cpp`: pure logic (semver,
  GitHub release parsing, opt-in preference helpers, asynchronous check state
  machine) and the platform HTTP transport/worker.
- Windows uses WinHTTP (`winhttp.h`). Linux uses `dlopen`/`dlsym` on the system
  `libcurl` (`libcurl.so.4` or `libcurl-gnutls.so.4`), so the launcher is not
  linked against libcurl and runs without it; TLS uses the system certificate
  store. Building on Linux needs the libcurl development headers, running does
  not. Android uses `HttpURLConnection` in `android/UpdateCheck.java`.
- `src/launcher/launcher.cpp` holds the toggle, background start/cancel, the
  Updates tab and the home notice. `host.cpp` reads the config tolerantly so a
  corrupt file keeps the preference off. `CMakeLists.txt` builds the new
  source.

## Localization

The eight UI strings live in `locales/<code>.json` for all ten locales
(`de-DE`, `en-US`, `es-ES`, `fr-FR`, `it-IT`, `ja-JP`, `ko-KR`, `pt-BR`,
`zh-CN`, `zh-TW`):

`updates`, `updateCheck`, `updateCheckHint`, `updateChecking`,
`updateAvailable` (contains one `v%s` placeholder), `updateOpen`,
`updateUpToDate`, `updateError`.

The launcher reads them through `tr()`, `trf()` and `action()`; no visible text
is hardcoded in the update UI.

## Tests

`tests/run_update_tests.sh` builds and runs the offline deterministic suite:

- `tests/update_version.cpp` — semver parsing/comparison, GitHub release
  parsing against local fixtures in `tests/fixtures/update/` (newer, equal,
  older, prerelease, draft, invalid tag, truncated JSON, HTTP 403/404, release
  list fallback), toggle persistence (default off, round trip), and the async
  state machine (timeout/error, throwing transport, prompt cancellation, idle
  state).
- `tests/update_curl_test.cpp` + `tests/update_curl_mock.cpp` — the real Linux
  transport from `update_check.cpp` against a fake `libcurl.so.4` loaded via
  `LD_LIBRARY_PATH`; no socket is opened.
- `tests/update_locales.py` — the eight keys in all ten locales, placeholder
  consistency, and that the Updates tab uses only localized strings.

Options for the script: `--runs N` (default 5), `--sanitize` (ASan/UBSan build)
and `--build DIR`. It needs `g++`; the fake libcurl build uses `pkg-config`
libcurl flags when available.

The launcher smoke test includes `verifyUpdateUi()` (toggle persistence with
the option on, off and missing; no check while disabled; foreign release URLs
rejected; the home notice rendered in pt-BR, en-US and ja-JP into
`generated/ui-update-*.bmp`). Run it from the build output directory:

    ./LondonRecompiled --smoke

`--verify` covers the rest of the launcher and is unchanged.
