# Music player (launcher)

The launcher has an optional **Music** page (menu entry `Música` / `Music`, or
"Music" when the UI language is English). It plays the game's own sequenced
music extracted from the player's disc copy, and can save ("Baixar" /
"Download") any track or all of them as standard WAV files into a folder on
the player's own computer. Nothing musical ships with the package or lives in
Git: everything is derived at runtime from the disc the player already
provided.

## Where the music is on the disc

All sound data lives in `SOUND.PAC` (ISO sector 14497, 5,982,208 bytes, not in
`S/`). The disc has a single data track, so there is **no CD-DA and no XA
music**. The 112 MB `SM.` movie (BANDAI.STR) is video with its own audio stream
and is not part of the music set.

`SOUND.PAC` layout (all little-endian):

- `0x000`: `u32 count = 83`
- `0x004`: `u32 totalSize = 5,980,160` (sum of the entry sizes)
- `0x008`: 83 × `(u32 id, u32 size)`, ids `0..82` in order
- `0x800`: entry payloads back to back (sector aligned; file = `0x800 + totalSize`)

Each entry is a small container:

```
u32 blockCount, u32 bodyBytes
blockCount × (u32 blockId, u32 blockSize)
blockCount × payload bytes (sum = bodyBytes)
```

Blocks inside one entry are:

| Block | Magic | Meaning |
| --- | --- | --- |
| VAB header | `pBAV` | PsyQ libsnd VAB header (program table, tone pages, 256-entry VAG size table) |
| SEQ score(s) | `pQES` | PsyQ libsnd SEQ score (one or more per entry) |
| VAG body | (no magic) | raw SPU-ADPCM sample data addressed by the VAB size table |

### Classification of the 83 entries

A music entry was identified structurally, not by guessing from size:

- VAB bank with more than one program (multi-instrument) **and** a `pQES`
  score that parses cleanly, has at least 40 key-ons and lasts 5 s or more.

Result: **27 music entries**, **55 sound-effect / jingle entries** (single
program, short score), **0 skipped**. One pair of entries shares identical
score bytes: entry 60 and entry 82 carry the same SEQ, but only entry 82's VAB
contains the programs the score uses (1, 14, 15, 16); entry 60's bank (programs
0–5) would drop 88 of the 167 notes. The builder therefore keeps entry 82 and
counts entry 60 as a duplicate (1 duplicate). Entry 62 (see below) exists only
on the disc and is not in the public PSF set.

### SEQ (pQES) format as used here

- `0x00` magic `pQES`
- `0x04` `u32 BE` version: `1` = current 15-byte header (used by all 27 music
  entries), `0x0001xxxx` = older 13-byte header
- current header: `u16 BE` PPQN (480 in every music entry), `u24 BE` initial
  tempo (µs per quarter note), `u8` time numerator, `u8` time denominator;
  events start at offset 15
- VLQ deltas, running status. `FF 51 tt tt tt` sets tempo (no length byte),
  `FF 2F` ends. After a meta event the retail driver latches `0xFF` as running
  status, so a meta event is always followed by a full status byte.
- Used events: `9n/8n` notes, `Bn` controllers (7/10/11 volume and pan,
  `63=20` loop start, `63=30` loop end, `7B/78/79` all-notes-off), `Cn` program
  change, `En` pitch bend, `Dn` channel pressure (skipped).
- Loop markers in this game are CC `63` = 20 (loop start) then 30 (loop end).
  Every looping track has one loop span; entry 62 (prologue cue) has none.

Durations come from the tempo map; the 26 tracks present in the public PSF set
match the published PSF `[TAG]length=` values to within one second (26/27;
the 27th, entry 62, is the 8.59 s prologue cue that the public rip omits).

### VAB (pBAV) parsing

- header 0x20 bytes: `ps` (program count) at +0x12, `ts` at +0x14, `vs` at
  +0x16, master volume +0x18, master pan +0x19 (all u16 LE)
- program table: 128 × 16 bytes at +0x20; `tones` at +0, `mvol` at +1, `mpan`
  at +4; tone pages are stored densely, so the page of a used program is its
  rank among the used programs (unused slots keep `tones = 0` and key no voice)
- tone pages: `ps` × 16 × 32 bytes at +0x820: `prior, mode, vol, pan, center,
  shift, min, max, …, pbmin (+12), pbmax (+13), adsr1 (+16), adsr2 (+18),
  vag (+22, s16)`
- size table: 256 × u16 LE immediately before the VAG body; entry 0 is a
  spacer, sample *n* starts after sizes `1..n-1` have been added (in 8-byte
  units). Getting this off by one was the only real bug found on the way; the
  game's own SPU addresses confirmed the corrected offsets.
- header size `0x20 + 0x800 + ps·16·32 + 512`; the VAG body begins there.

### Synthesizer

The player does not use an external emulator. It drives the **same SPU mixer as
the recompiled game** (`src/runtime/spu/mixer.inc` included in
`lmusic::Spu`), so the output is what the game itself renders:

- pitch table `floor(0x1000 · 2^(k/192))`, `k = (note + 60 − center) mod 12 · 16
  + min(shift>>3, 15)`, octave shift `q − 5`; pitch bend uses `pbmin/pbmax`
- note volume chain: `vel · channelVol/127 → ·VAB mvol → ·program mvol → ·tone
  vol`, then pan stages (tone, program, channel) and the SPU square curve
  (`v² / 0x3fff`); ADSR1/ADSR2 are copied verbatim from the tone
- layered key ranges: one voice per tone whose `[min,max]` covers the note
  (the bank's tone counts in these entries are 1, so 27/27 tracks key exactly
  one voice per note; no dropped notes)
- 24 SPU voices, reuse of the oldest keyed voice when full; CC 7/11/10 remix
  sounding voices live; all-notes-off releases a channel

### Why this is the real music (verification performed)

1. **Against the game itself.** `tools/dev` captures (not committed) booted the
   recompiled game on the local disc, recorded 30 s of PCM and read the game's
   SPU voice registers from the emulated machine while the prologue cue played.
   Our player at t = 1.83 s / 2.83 s presents the same voices: `volL 5866,
   volR 5866, pitch 2315, adsr1 0xaaee, adsr2 0xdceb` and `volL 1791,
   volR 1268, pitch 1299, adsr1 0xabff, adsr2 0xdfec`; the sample address
   deltas between VAGs (0x1d20) also match. Waveform cross-correlation with
   the game PCM reaches ~0.5–0.7 on aligned windows, RMS envelope correlation
   0.84, and a 12-bin chroma matcher over the whole cue identifies it as
   SOUND.PAC entry 62 at lag 0.00 s (next best candidate less than half the
   score). Those register values are asserted by `--verify`'s `testMusic()`.
2. **Against the public PSF set** (Zophar's Domain, "London Seirei Tanteidan"
   PSF, 26 files). Each PSF embeds the same SEQ bytes; all 26 match a
   SOUND.PAC entry 1:1 and the durations computed here match the PSF tags.
   The PSF files cannot be played by a stock player (they are EXE rips), but
   they give an independent ordering, `01..26`, used as the playlist order.
3. **Frames, durations and range.** `--verify` renders every track to the end
   through the dispatch path: 27 tracks, 2048 s total, peak 5100..26525 (no
   clipping), min RMS 721, all `ended`, zero dropped notes.

## Credits and titles

- **Composers:** the game's ending credits (`S/19.`, Shift-JIS) list
  `音楽　菊池幸範　小川祐司` — Yukinori Kikuchi and Yuji Ogawa. This is the
  only attribution source found on the disc; VGMdb's release entry (30236)
  carries the same two names and no per-track breakdown. Public sources checked
  (Zophar PSF tags, khinsider listing, VGMdb) publish **no track titles**.
  Therefore every track is credited to both composers and the UI states that
  the source does not attribute individual tracks.
- **Titles:** `title` is empty in the manifest and `title_status` is
  `unconfirmed`. The UI numbers the tracks `Faixa 01..27` following the public
  PSF order (01–26) and the SOUND.PAC bank order, and shows the pending note.
  Track 27 is SOUND.PAC entry 62, the prologue cue absent from the PSF set;
  it was identified by matching the game's own opening audio (see above).
- The launcher's music page and `CREDITS.md` show these credits alongside the
  existing Cabal Translations credits; the original game remains with its
  rights holders and no music data is redistributed.

## Local library and cache

- Location: `<data>/music-v1` in portable mode (`recompdata/music-v1`), or
  the profile `music-v1` directory in the development build.
- Contents: `manifest.json` (`schema: london-music-v1`) plus `banks/<entry>.seq`
  and `banks/<entry>.vab`. Each track entry records block ids, sizes, SHA-256
  of both files, durations, loop markers, note counts, VAB program/VAG counts,
  title status, composer list and the PSF reference when one exists.
- The builder writes into `music-v1.building` and swaps the directory in at the
  end, so a partial build never replaces a good library.
- Loading verifies schema, file presence, size and SHA-256 of every asset. A
  missing, truncated or modified asset marks the library not ready; the
  launcher page then offers "Extrair músicas da cópia original" and every
  `musicPlay` call falls back to a rebuild once. This is how an incomplete
  cache recovers (`testMusic()` 5).
- Extraction happens (a) at the end of the portable first-run preparation,
  phase 8 "Extracting music from the original disc..." into the data
  directory, and (b) at launcher start / from the page button for existing
  installations whose library is missing or stale. Any failure (missing disc,
  bad index, I/O error) is caught, stored as `music-error.txt` in the data dir
  and only disables the Music page; the game still starts and plays.

## Host protocol and UI

`host.cpp` dispatch operations (no secrets, local only):

| op | argument | result |
| --- | --- | --- |
| `musicReload` | `rebuild` | rebuilds the library; error text in `out` on failure |
| `musicPlay` | track index | loads SEQ+VAB and starts playback; rebuilds once if an asset fails verification |
| `musicMix` | frames (≤735) | writes stereo S16 44.1 kHz frames into `samples`, returns the frame count |
| `musicState` | – | JSON `{loaded, track, pos, dur, ended, key_ons, dropped}` |
| `musicSeek` | seconds | restarts the score at that position with the sounding notes re-keyed |
| `musicStop` | – | drops the player |

The `status` JSON gained a `music` object (`ready`, `error`, `dir`, counts and
the track list) that the page renders.

The launcher page (`src/launcher/music.inc`) mirrors the game's look: dark
green panel, brass frame, vinyl ornament, serif display font where available.
Controls: now playing card (title, composer, wrapped so long accented titles
never clip), Previous / Play-Pause / Next, seek bar with time labels, volume
(0–100), Repeat (Off / All / One), Shuffle, scrollable playlist with number,
title, composer and duration, selected-track facts (SOUND.PAC entry, note
count, PSF reference) and the pending-title/credits/pass/local notes. Clicking
a row starts that track. Volume, repeat and shuffle persist in
`launcher.json` (`musicVolume`, `musicRepeat`, `musicShuffle`).

Audio routing: the page mixes 735-frame chunks (60 Hz) with the real clock,
applies the music volume, and pushes into the existing SDL audio stream after
clearing it; it reads `musicState` to advance the bar. `playing == true` (game
started, resumed or replayed) stops and clears the player first, so music and
game audio never overlap. The music page never touches the game's own PCM
path. Playback covers one full pass per track (intro through the end of the
loop body); Repeat continues into the next track or restarts.

Localization: `locales/pt-BR.json` and `locales/en-US.json` carry the 47 new
keys (`music*`, `setupStepMusic`, `setupDetailMusic`); other locales fall back
to English through `tr()`.

## Download / export (`Baixar`)

The music page can save tracks to the player's own computer:

- **`Baixar`** on each playlist row exports that track; **`Baixar todas`** on
  the playlist header exports all 27. A native folder picker asks where to
  save (default suggestion: `<Music>/London Seirei Tanteidan`, created on
  first use; the last folder is remembered for the session). On Android, where
  SDL has no folder picker, the default folder is used directly.
- While exporting, the row shows a progress bar, `Baixando N / 27 (P%)` and a
  `Cancelar` button; the download buttons are disabled. Completion shows
  `N faixa(s) salva(s) — <folder>` plus `Abrir pasta` (a `file://` URL through
  `SDL_OpenURL`). Errors (no write permission, missing disc/library, ...)
  appear in red in the same line or in the page error area.
- Existing files are never overwritten silently: the launcher shows a
  confirmation modal listing them, with **Substituir**, **Salvar com outro
  nome** (highlighted as the safe action; appends ` (2)`, ` (3)`...) and
  **Cancelar**. The modal and the idle hint also state that the files come
  from the player's own disc and that the work's rights remain with their
  holders.
- Every write goes to a `.part` file in the destination folder and is renamed
  into place after a complete flush; cancelling or failing removes the partial
  file. Nothing is written into the app, profile, save or config folders, and
  no music file is ever committed, packaged or fetched from the network.

### Why WAV and where the audio comes from

The disc has no ready-made music files: the single data track has no CD-DA
and no XA, and `SOUND.PAC` holds only PsyQ VAB banks, SEQ scores and SPU-ADPCM
VAG samples (see "Where the music is on the disc"). The audible music only
exists once the SPU synthesizes it. Export therefore renders each track
offline through the same `lmusic::Player` and SPU mixer as playback, to the
end of the score (intro, loop body and release tail), trims trailing silent
frames and writes a standard RIFF/WAVE file: PCM, stereo, 16-bit, 44.1 kHz.
That is lossless at the source's native rate and resolution and bit-identical
to the PCM the launcher feeds to SDL (asserted by `testMusic()`); no encoder
library is bundled, so OGG/FLAC are deliberately not produced. One track is
typically 10–20 MB (about 343 MiB for all 27). Because trailing silence is
trimmed, file lengths differ slightly from the score end marker (some tracks
a little longer from the release tail, a few shorter); the full set exported
here is 2042.9 s of audio from 2035.1 s of score. On the development host all
27 tracks exported in 6.4 s (about 320× realtime) on the background worker
while the launcher UI stayed responsive.

Filenames are `<NN> - <Faixa|Track> <NN>.wav` (the localized track word from
the UI; a confirmed manifest title would replace it) and WAV `LIST/INFO` tags
carry the title (`INAM`), composers (`IART`), album (`IPRD`), track number
(`ITRK`), software (`ISFT`), an informational comment (`ICMT`) naming the
SOUND.PAC entry, the PSF reference, loop points when present, the unconfirmed
title status and the renderer/rate, and `ICOP` with the copyright notice.
Tags are plain ASCII (Portuguese without accents) for maximum reader
compatibility, since no official track titles exist to tag yet.

Screenshots: `docs/screenshots/launcher-music-download.png` (saved status),
`launcher-music-download-progress.png` (export running) and
`launcher-music-download-conflict.png` (overwrite confirmation).

### Export host protocol

| op | argument | result |
| --- | --- | --- |
| `musicExportStart` | JSON `{dir, tracks: "all" \| [i,...], overwrite, unique, label}` | starts a background render; reply is the normal status JSON (`music.export`), with `needs_confirm` + `conflicts` when files exist and neither overwrite nor unique was asked |
| `musicExportState` | – | JSON `{active, finished, done, total, index, title, file, dir, error, cancelled, count, bytes, elapsed, percent, needs_confirm, conflicts?}` |
| `musicExportCancel` | – | requests cancellation of the running export; returns the current state JSON |

`status()` embeds the same object as `music.export`. Start validates and
creates the destination folder with a write probe, ensures/rebuilds the music
library if its cache is missing, copies and hash-verifies the selected tracks'
assets on the caller's thread, then renders in one worker thread so the UI
stays responsive. The worker owns its copies of the assets and its own
`lmusic::Player`, so it never shares the library cache or the player state
with the launcher's music page.

## Limitations and pending items

- **Windows was not rebuilt on this host.** The new headers are
  platform-neutral C++20, `install.cpp` uses only `std::filesystem` for phase 8
  and the launcher code uses SDL3/ImGui only, but only the Linux portable and
  development builds were compiled and executed here. The download action uses
  `SDL_ShowOpenFolderDialog` (native on Windows/Linux); on Android, where SDL
  has no folder picker, it saves to the default folder directly and was not
  compiled or run here. The automated smoke test substitutes a fixed folder
  for the native dialog (an OS dialog cannot be driven headlessly), so the
  dialog itself is not covered by an automated click.
- **Download format is WAV only.** The disc has no premixed audio, so exporting
  means rendering the score through the same SPU mixer as playback (one pass,
  no reverb, same as the player). Files are 16-bit stereo 44.1 kHz WAV with
  ASCII RIFF `INFO` tags; OGG/FLAC would need a bundled encoder and are not
  produced. Trailing silence is trimmed, so lengths differ slightly from the
  score end marker. Titles remain unconfirmed and per-track composer
  attribution is not claimed, as above.
- **Titles are unconfirmed.** No official track-name list exists in the game
  data or the public sources checked; the page says so. Track 27 (entry 62,
  the prologue cue) has no public counterpart at all.
- **Per-track composer attribution is not claimed.** Only the two-composer
  game credit is documented.
- The player plays the score once (intro plus loop body) instead of looping
  forever on its own; Repeat (All/One) drives continuation. The loop points are
  recorded in the manifest if infinite looping is wanted later.
- Timing follows the SEQ tempo map exactly. The retail driver quantises its
  ticks to vsync; measurements against the game show the same musical content
  with at most a few tens of milliseconds of drift over a track.
- Reverb/echo is not modelled because the shared runtime mixer does not
  implement it either; output therefore matches the recompiled game, not a
  hardware SPU with studio effects.
- Sound effects and jingles (the other 55 entries) are classified but not
  exposed as tracks; voices are not part of the music data.

## Tests

- `LondonRecompiled --verify` → `testMusic()`: fresh build from the local disc
  (83 containers, 27 music / 55 SFX / 1 duplicate / 0 skipped), manifest
  fields, credits, title status, duration checks, full render of all 27 tracks
  without clipping or dropped notes, SPU register equality with the game
  capture, seek, state JSON, stop, damaged-asset and missing-manifest recovery,
  and a negative build with a bad disc path that leaves the disc intact.
  Export coverage: one-track and all-27 WAV export with RIFF/INFO tag and
  duration checks, PCM byte-identical to the live player, conflict detection,
  unique names, overwrite of a damaged file, non-folder and read-only
  destination rejection, cancel without leftover `.part` files, missing
  cache recovery from the original disc, and a missing disc + cache refusal.
- `LondonRecompiled --smoke`: `verifyMusic()` drives the real page with the SDL
  renderer: 27 rows, real mouse click on a playlist row starts that track,
  audio frames are queued in the SDL stream and the position advances, pause
  holds and resume advances, next/prev, shuffle picks another track, repeat-one
  restarts the 8.59 s cue, repeat-all wraps the last track to the first,
  repeat-off stops at the end, screenshots `generated/ui-music.bmp` and
  `generated/ui-music-long.bmp` (long accented title wraps in card and row),
  and starting the game stops the player. Download coverage clicks a row
  `Baixar` while a track is playing (SDL's own `SDL_LoadWAV` decodes the saved
  file and playback keeps advancing), starts `Baixar todas`, checks the
  progress state, cancels, confirms `Substituir` and `Salvar com outro nome` in
  the overwrite modal, checks the page does not overflow, and saves
  screenshots `generated/ui-music-download*.bmp` (archived in
  `docs/screenshots/launcher-music-download*.png`).
- CHD and portable Linux: the `build-chd` development build (disc extracted
  from the CHD at configure time) and the Linux portable build (`--verify
  --game "<disc>.chd"`, in-app CHD extraction) both pass the full suite,
  including all export tests; the development build prepared from the BIN
  passes too.
- Real audio device: the packaged portable build ran the smoke with the default
  PipeWire/Pulse server; `pactl` showed an uncorked `LondonRecompiled` sink
  input and a 20 s monitor recording of the default sink contained the played
  audio (peak 5675).
- Portable package rebuilt with `scripts/package-portable-linux.py`; the
  archive contains no music, `.seq`/`.vab`/`.psf`, disc or runtime data files,
  and the package smoke + `--verify` pass against an existing prepared data
  directory with the library extracted into `recompdata/music-v1`.
