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
- Accent glyphs come from `codec/glyphs.json` and are injected by the same renderer hooks. `base`
  is the ASCII base letter whose width-table entry advances the glyph, `base_width` must equal that
  entry, and every row's ink must stay inside those columns so the accent never touches the next
  letter.
- Regular dialogue with the `0x0F` player-name token is still skipped. Script UI uses
  `dynamic_name` templates with `{name}` and checks width with eight W characters.
- Each line must fit `max_line_width_px` (280 px) using the width table at FNT offset 0x1100
  (`codec/widths_134f20.json`); the builder checks it.

## Pipeline (tools/)

Requires the build directories from `docs/LINUX.md` (`build-linux/private/generated/`).

1. `python3 tools/extract_dialogue.py` – scans the JP ISO and the English ISO from the build
   output, pairs dialogue records exactly like `englishCaptionKeys()` in `host.cpp`, and writes
   `work/dialogue.jsonl` (8061 ordinary records) and `work/script_ui.jsonl` (other A2 modes
   and `/s` choices, including file offsets). Separate files keep batch numbering stable.
   The opening is **A2 mode 04**, starting at `S/00.@0x2008`, not plain ASCII. Cabal
   dictionary tokens can contain control-like bytes. Edit `tools/script_ui.pt-BR.json`
   by JP hash, with one line per option after the prompt. The builder restores the
   original `0C` cursor/indent prefixes and rejects contradictory shared EN blocks.
2. Translate batches. Put `{ "<id or unique id prefix>": "<pt-BR text>" }` in a JSON file under
   `work/incoming/` and merge with
   `python3 tools/add_batch.py work/incoming/<file>.json [--replace]`.
   Existing translations live in `work/translations/batch_001.json`.
3. `python3 tools/build_package.py` – normalises text, checks block size/width/encoding, and
   regenerates everything under `translations/pt-BR/` (glyphs, widths, chapter, manifest, lines).
   Glyph bitmaps are composed from the game's own 12-row FNT letter (decoded from
   `FONT/FNT.` + `FONT/CODE.TBL`) plus a short diacritic; 27 glyphs cover á à â ã é ê í ó ô õ ú ü ç
   and the uppercase forms plus ñ/Ü placeholders. Lowercase accents occupy rows 0-1 with row 2 as a
   clean gap above the letter body (rows 3-9); accented capitals drop one body row and put a 1-row
   accent on row 0. Each glyph's `base` must be the plain ASCII base letter: `host.cpp` reads
   `base[0]` as the width-table index, so a UTF-8 byte would advance every accent by the wrong
   amount and collide with the next letter.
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

- Package integrado (t_b9147d3f) a partir do lote validado do clone
  (`~/projetos/lst-ptbr/work/translations/batch_001.json`, 8.061 registros de
  diálogo, incluindo `tools/locations.pt-BR.json` e `tools/script_ui.pt-BR.json`
  com 603 chaves / 592 blocos de script UI): `lines.json` tem 8.796 chaves
  (8.653 IDs de fala + 143 páginas/CB/CE) e `chapters/ch01.json` tem 8.670
  entradas (8.061 diálogos + 592 script UI + 17 CB/CE). Os 192 registros com
  token de nome do jogador (`0x0F`) agora viram entradas estáticas (texto fixo
  ou `{name}` -> `0x0F`), em vez de ficar só em `lines.json`. `--verify` fecha
  8.653/8.653 registros no disco e pareados ao inglês. **Lacuna conhecida**:
  ~3.765 registros de diálogo ficam fora do índice do extrator (o
  `en_plausible()` de `tools/extract_dialogue.py` rejeita os bytes de controle
  usados como dados pelo dicionário do patch de fã, `0x10-0x15` + 2º byte) e
  continuam em inglês em jogo; há ainda 7 IDs com segunda variante inglesa
  (10 locais) e 3 blocos de script UI de 1 glifo (☆/パ/ぷ) fora do índice.
  Créditos/final em S/19 e SSXBASE (45 blocos modo 4) ficam fora de escopo
  (tarefa de imagens/cenas cancelada). Detalhes em `docs/PTBR-COVERAGE.md`.
- `tools/menus.pt-BR.json` supplies 100 resident UI strings (including the 17
  element/summon/flee battle labels), separate from dialogue.
  The menu builder compares Japanese slot bounds and English bytes. The runtime
  checks the source and terminator before writing. Bytes 05/06 plus a coordinate
  must not be treated as accents: the Água slot `exe@0x3964` is replaced from
  its row start without the `06 xx` prefix (`exe@0x3966` was a duplicate inside
  the same slot and was removed). The equipment list concatenates labels in a scratch buffer;
  use short ASCII labels there, not the parser-special bytes for ç or é.
- `tools/items.pt-BR.json` + `tools/build_items.py` carry item/equipment names and
  helps: `BTL/D/ITEM.DAT` (item-name 99, item-help 94), `FLD_ITEM.DAT` (67/66) and
  `SOUBI.DAT` (soubi-name 174, soubi-help 165), keyed by SHA-256 of the Japanese
  field. `build_items.py` emits 690 per-slot patches (`items` variant, schema
  `london-ptbr-item-v1`) and `host.cpp` finds each table in RAM by its
  untranslated header plus the stats tail of the first entry, replacing the fields
  in place. Limits: name <=18 encoded bytes (the guest copies the 20-byte name
  with a 19-byte strncpy; a 19-byte name is not NUL-terminated and crashes with
  `Interrupt failed`), help <=58 bytes and <=229 px per line; Japanese tables top
  out at 16 and 58 bytes. Window formatters copy translated names into scratch
  buffers and wrap on first parse, before the per-frame accent-miss registration;
  `ptbr_configure_texts()` passes the package strings to the module so the
  parser/width/glyph hooks recognise copied accents on that first parse (status
  screen list used to break at the first accented name).
- `--verify` checks JP/EN pairing. `tools/dev/test_script_ui.cpp` additionally checks
  the English S/00 script in disposable RAM, including choices and player names,
  and stages every static package entry to confirm real in-place replacement
  (8.666/8.666: all static dialogue + 592 script-UI blocks + 14 CB documents +
  3 CE prompts; zero padding + 00 0A trailer preserved).
- M/ page archives (`M/NP.` newspaper, `M/SS.` cases, `M/FG.` items, `M/MW.` notices,
  `M/KL.` dossiers, `M/SW.` destinations): 131 records (176 occurrences) are translated in
  `tools/pages.pt-BR.json` and built as the `pages` variant (schema `london-ptbr-page-v1`)
  by `tools/build_pages.py`, referenced from `manifest.json`. Each record mirrors the
  English patch line separators (`\r\n` after the first line then `\n` for newspaper/case/
  dossier bodies; `\r\x07` between item name/value/id and stats; `\n` for notices).
  At runtime `ptOverlayPageRead()` replaces all sectors of English disc reads of these files
  with the rebuilt archive, and the page work buffer is registered as an accent range while
  page text is present so the parser/renderer handles accent codes as glyphs. `--verify`
  also validates the six archives (131/131 records); `testScriptUI` still passes 807/807.
  In-game 320x240 captures checked newspaper, items, cases, destinations and dossiers
  (accents, no clipping); notice window text is covered by the same work-buffer range and
  window dump.
- CB documents (9 inventory IDs, 14 unique blocks including copies shared with M/ pages)
  live in `tools/pages.pt-BR.json` keyed by `page:`; CE reward/continue prompts (3) live
  in `tools/prompts.pt-BR.json` keyed by `ce:`. `build_pages.py` scans the S/ files for
  0xCB (size at +6) and 0xCE (size at +4) blocks, encodes LF-separated lines as the
  English patch does (0x0A breaks, `{s}` -> 0x0C 08 08, `{d}` -> 0x0E, `{name}` -> 0x0F),
  checks <=240 px lines and block capacity, and emits static entries carrying
  `opcode`/`size_off` plus the game control bytes. `host.cpp` keeps per-entry opcode/size
  offset and matches 0xCB headers with byte[1]==0 and 0xCE/A2 with mode<=4.
  `test_script_ui.cpp` stages all 824 static entries in disposable RAM (824/824);
  `--verify` closes 830/830 records, 131/131 pages and the menu set. `visible_text.py`
  now assigns English variants to CB/CE rows and validates raw control tokens in
  `ptbr`, so documents (9/9) and reward-retry (3/3) count as runtime. Private in-game
  320x240 captures checked every CB document and CE prompt (accents, line breaks, no
  clipping/overlap); the `{name}` address line was also probed with an 8xW name and the
  document window widened without clipping.
- Build `tools/dev/probe_ui.cpp` like the script test. Use SDL dummy drivers and
  `LONDON_TEST_ROOT` pointing to a private test directory. For a disposable field
  save in `probe-slot`, run `PROBE_LOAD=1 ./probe_ui 240 30 stats '5:4:10,25:4:8000,45:4:20,130:4:20'`.
  Replace 8000 by 2000 for gear, 4000 for save, or 1000 for inventory. Check the
  320x240 RGB frames after transitions. A RAM match is not a visual sign-off:
  later shops, tutorials, map variants and graphic labels need separate inspection.
- Refresh the launcher percentage after changing translations: run the private inventory
  (`tools/dev/visible_text.py`, see `docs/PTBR-COVERAGE.md`) and then
  `python3 -B tools/publish_coverage.py`, which rewrites `translations/pt-BR/coverage.json`.
  Use `python3 -B tools/publish_coverage.py --check` to detect stale package data. The launcher
  reads the installed file at startup and reloads it with the locales; packaging scripts reject
  a pt-BR package with lines but without valid coverage data. `--smoke` checks the parser,
  missing-file fallback, locale keys, totals and captures the home/language pages in pt-BR.
