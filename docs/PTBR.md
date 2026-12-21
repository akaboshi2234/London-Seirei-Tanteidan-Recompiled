# Brazilian Portuguese translation (work in progress)

The pt-BR translation is delivered as an external package under `translations/pt-BR/`:

- `lines.json` – subtitle table keyed by the SHA-256 of the original Japanese dialogue record
  (used by the launcher preview count, by `--verify`'s `testPortuguese()` and by the JP edition
  when the package is enabled). Each value is free-form UTF-8 text; there is no length limit
  besides the 2048-byte validation cap.
- `manifest.json` (schema `london-ptbr-manifest-v2`) + `codec/` + `chapters/` – the runtime text
  replacement package used by the "Português (Brasil)" game language on the English edition.
  `chapters/ch01.json` lists static entries `{id, en_raw_hex, ptbr, block_size}`. At runtime
  `patchEnglishDialogue()` finds the English text block in RAM by its raw bytes, checks the
  block size, and writes the Portuguese bytes in place.
- `coverage.json` (schema `london-ptbr-coverage-v1`) – aggregate game-text coverage shipped to
  the launcher: translated/total IDs for dialogues, menus/UI, items/skills, plus the count of
  image/scene resources awaiting review. Only counts are published (never the private inventory
  or conflicts report). `tools/publish_coverage.py` builds it from the inventory `coverage.json`;
  the launcher recomputes percentages from these counts and shows `Português (Brasil) — NN%`
  plus the per-category breakdown on the Language page. If the file is missing or invalid, the
  launcher falls back to `Português (Brasil)` without a percentage.

## Constraints of the runtime package

- `block_size` is the size in bytes of the original Japanese record payload (2 bytes per JP
  char). The encoded Portuguese text plus a NUL terminator must fit in `block_size`.
  Accented letters are single bytes (see the accent code map in `tools/build_package.py`);
  no ligature compression is available because the English font's ligature table is unknown.
  Keep translations terse where the block is small. Entries that do not fit are left out of
  the package (the English line stays on screen) but remain in `lines.json`.
- Symbols `@ # $ % & * + = < > [ ] ^ _ ` { | } ~` are reserved as accent codes; do not use them
  literally in translations. The 8 accent codes on parser-special bytes (`0x05 0x06 0x16`-`0x1B`)
  rely on the runtime hooks in `src/runtime/cpu/program.cpp`.
- Records whose English text contains the `0x0F` player-name token (`en_has_name` in
  `work/dialogue.jsonl`) need the dynamic-name entry format; they are currently skipped
  (8 of the first 157 lines).
- Each line must fit `max_line_width_px` (280 px) using the width table at FNT offset 0x1100
  (`codec/widths_134f20.json`); the builder checks it.

## Pipeline (tools/)

Requires the build directories from `docs/LINUX.md` (`build-linux/private/generated/`).

1. `python3 tools/extract_dialogue.py` – scans the JP ISO and the English ISO from the build
   output, pairs dialogue records exactly like `englishCaptionKeys()` in `host.cpp`, and writes
   `work/dialogue.jsonl` (8061 unique records: `id`, `jp`, `en_raw`, `en_has_name`, `files`).
2. Translate batches. Put `{ "<id or unique id prefix>": "<pt-BR text>" }` in a JSON file under
   `work/incoming/` and merge with
   `python3 tools/add_batch.py work/incoming/<file>.json [--replace]`.
   Existing translations live in `work/translations/batch_001.json`.
3. `python3 tools/build_package.py` – normalises text, checks block size/width/encoding, and
   regenerates everything under `translations/pt-BR/` (glyphs, widths, chapter, manifest, lines).
   Glyph bitmaps are rendered from DejaVu Sans at 11 px; 27 glyphs cover á à â ã é ê í ó ô õ ú ü ç
   and the uppercase forms plus ñ/Ü placeholders.
4. Copy `translations/` into `build-linux/play/` (or rebuild) and run the checks below.

## Checks

```sh
cd build-linux/play
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
./LondonRecompiled --verify      # prints "pt-BR records matched on disc: N/N" and "... mapped to English: N/N"
```

`--verify` also validates and loads the manifest-v2 package; any package error is printed as
`pt-BR package: <reason>`. For a fuller check, `tools/dev/selftest_host.patch` adds a
`--selftest-ptbr` option to `host.cpp` that prints the loaded package counts and runs
`patchEnglishDialogue()` against synthetic RAM blocks for every entry (expected: all `ok`).

## Status

- 157 of 8061 dialogue records translated (S/00. complete, S/01. first 100 lines).
- 149 of the 157 are in the runtime package; 8 are dynamic player-name lines (skipped).
- Prologue narration boxes ("London, the 19th century…") are not 0xA2 dialogue records and are
  not covered by this package; they still need their own text source.
- `--verify` reports 157/157 keys matched on disc and mapped to English; package loads cleanly.
- Refresh the launcher percentage after changing translations: run the private inventory
  (`tools/dev/visible_text.py`, see `docs/PTBR-COVERAGE.md`) and then
  `python3 -B tools/publish_coverage.py`, which rewrites `translations/pt-BR/coverage.json`.
  Use `python3 -B tools/publish_coverage.py --check` to detect stale package data. The launcher
  reads the installed file at startup and reloads it with the locales; packaging scripts reject
  a pt-BR package with lines but without valid coverage data. `--smoke` checks the parser,
  missing-file fallback, locale keys, totals and captures the home/language pages in pt-BR.
