# Update checker

The launcher has an opt-in "Check for updates" option (Settings → Updates).
It is off by default.

When enabled, the launcher asks GitHub for the latest non-draft release of
`akaboshi2234/London-Seirei-Tanteidan-Recompiled` and compares its `tag_name`
with the launcher version. It never downloads or installs anything. If a newer
version exists, it shows the version and an "Open release" button that opens the
release page in the default browser. If the check fails, the launcher keeps
working and shows a friendly error only when the user opens the Updates page.

Implementation:

- Windows: WinHTTP (`winhttp.h`).
- Linux: `dlopen`/`dlsym` on the system `libcurl` (`libcurl.so.4` or
  `libcurl-gnutls.so.4`); the launcher is not linked against libcurl and runs
  without it. TLS uses the system certificate store/timeouts.
- 3 s connect, 5 s total, 1 MB response cap, `CURLOPT_NOSIGNAL`, User-Agent
  set, HTTPS only.
- Only tags starting with `v` and release URLs under the project's GitHub
  repository are accepted.

The setting is persisted as `checkUpdates` in the launcher config.