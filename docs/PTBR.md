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
   `python3 tools/extract_dialogue_extra.py` – scans the same discs for the A2 mode 0/1 blocks
   skipped by `en_plausible()` (fan-patch dictionary/ligature bytes used as data, e.g. a
   control byte right after the `0x10-0x15` leads) and writes `work/dialogue_extra.jsonl`
   (3.765 records; the EN payload is matched as opaque bytes, never parsed as controls) and
   `work/dialogue_variants.jsonl` (extra EN block bytes of ids already indexed in
   `dialogue.jsonl`/`script_ui.jsonl`). Neither main file is modified.
2. Translate batches. Put `{ "<id or unique id prefix>": "<pt-BR text>" }` in a JSON file under
   `work/incoming/` and merge with
   `python3 tools/add_batch.py work/incoming/<file>.json [--replace]`.
   Existing translations live in `work/translations/batch_001.json`; the out-of-index batch
   lives in `work/translations/batch_002.json` (3.765 entries), keeping both index sets separate.
3. `python3 tools/build_package.py` – normalises text, checks block size/width/encoding, and
   regenerates everything under `translations/pt-BR/` (glyphs, widths, chapter, manifest, lines).
   It also appends `batch_002.json` as static entries matching every EN variant of each extra
   record, and the extra variants from `work/dialogue_variants.jsonl`, reusing the record's
   primary pt-BR text; shared English blocks with conflicting text abort the build.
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

- Package integrado (t_3cf088e1) com os 3.765 diálogos fora do índice do
  extrator, revisados em 3 lotes (`batch_002_fixes_{1,2,3}.json`) e mesclados
  em `work/translations/batch_002.json`: `lines.json` tem 12.606 chaves
  (12.418 IDs de fala + 143 de páginas/CB/CE + 45 blocos de epílogo/créditos)
  e `chapters/ch01.json` tem 12.447 entradas (12.443 estáticas + 4 templates
  de nome dinâmicos: 8.061 diálogos + 3.721 blocos dos 3.764 registros extras
  com EN válido + 11 variantes EN de ids já indexados + 637 registros de
  script UI — 633 estáticos — + 14 CB + 3 CE).
  `--verify` fecha 12.463/12.463 registros no disco e pareados ao inglês.
  O 3.765º registro extra (`0710db49`, `S/02.@0x5efc2`) tem bloco EN todo
  zerado no patch de fã: fica em `lines.json`, sem bloco inglês para trocar.
  Conflitos de bloco EN compartilhado resolvidos na integração: `aa3ee0bb`
  (documento CB/página) unificado ao texto revisado; `393231` ("921") entre
  JP ９１２ e JP ９２１ e `4912dd60` ("I'm sorry...") entre ごめんなさい e
  かなしぃある ficam com o texto do EN/JP majoritário; `8c9ac298` (`Ugh` ->
  `Argh`) deixou de colidir com o bloco EN de `21b8daf1`. As 11 ocorrências
  de "Espectro" em `tools/pages.pt-BR.json` viraram "Specter" (glossário).
- Paridade final (t_21e3d18c): os 45 blocos modo 4 que faltavam em
  `S/19.`/`SSXBASE.` entraram em `tools/script_ui.pt-BR.json` — 23 quadros do
  epílogo datilografado ("Um novo dia começa\npara os jovens detetives...",
  um prefixo por quadro, como o patch EN) e os créditos (19 IDs + 3 cópias:
  cargos traduzidos, nomes próprios em romaji como no EN). Os cargos não usam
  `~...~` do EN porque `~` é código reservado de acento (ñ); os blocos
  estágios cabem no payload JP e em <=240 px (máx. 176 px). Os 3 blocos que o
  EN lista como cópia em `SSXBASE.` têm payload JP próprio e foram traduzidos
  com o mesmo texto do original. **Fora de escopo/skipados**: 16 blocos de
  1 glifo com payload de 2 bytes (13 modo 0/1: ‥ う ！ 港 あ む ？ ★ 左 上
  下 右 次; e 3 de script UI: ☆ パ ぷ), os 27 slots `exe-*` (ilhas de
  depuração do EXE, grade kana de nome e resultados dinâmicos cobertos por
  `program.cpp`) e 1 registro extra sem bloco EN (`0710db49`).
  `test_script_ui` estagia 12.443/12.443 entradas estáticas em RAM; cobertura
  publicada 13.871/13.915 (99,7%; diálogos 99,9%, menus/UI 95,9%,
  itens/habilidades 100%). Detalhes em `docs/PTBR-COVERAGE.md`.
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
  (12.443/12.443: 8.061 dialogue + 3.721 extra dialogue blocks + 11 EN variants
  + 633 static script-UI/epilogue/credits blocks + 14 CB documents + 3 CE prompts;
  zero padding + 00 0A trailer preserved).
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
- Weapon/character skill menus (`t_343501d8`): the battle engine copies individual
  210-byte records out of `BTL/D/W_*.DAT` into RAM (0xB0310..0xB46F8) and builds the
  weapon-skill submenu from those copies, so patching only the whole table left the
  options in English. `ptBuildItemTables()` now keeps the translated `W_*` records and
  `ptScanSkillRecords()` replaces name/help in matching copies (exact 210-byte record,
  or a unique name+help match) and registers their accent ranges. All 794 skill fields
  and 357 record copies are staged by `tools/dev/test_skills.cpp` (0 failures); in-game
  slingshot menu, status/equipment and battle result windows checked in pt-BR. Coverage
  unchanged: itens/habilidades 1.166/1.166 (100%), 1.484 occurrences, `publish_coverage.py
  --check` OK. Details in `docs/PTBR-COVERAGE.md`.
