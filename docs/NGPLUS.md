# New Game+ (hidden, disabled by default)

New Game+ is implemented but **not exposed to players**. The launcher only
shows the option when the host reports it enabled, and the host refuses the
`newGamePlus` operation otherwise. This stays off in releases until the QA task
validates the feature end to end.

## Enabling for tests / QA

Any one of these enables it (checked on each status request):

- environment variable `LONDON_NGPLUS=1`;
- a file named `ngplus-test.flag` inside the profile folder (`profile/` in the
  portable package, `~/.local/share/LondonRecompiled/SLPS01787/` on Linux,
  `%LOCALAPPDATA%\LondonRecompiled\SLPS01787\` on Windows);
- building with `-DLONDON_NGPLUS_ENABLED`.

Without one of those, the status JSON reports `"ngplus": false`, the home page
has no button and `newGamePlus` returns an error without changing anything.

## Behaviour

1. The hidden home-page button opens a modal warning (localized in all ten
   launcher languages, including pt-BR) with **Cancel** and **Confirm**
   buttons. The warning states that New Game+ restarts the original campaign
   from the Prologue (chapter 0), keeps the player's progress and erases the
   unlocked chapters, their snapshots and the replay autosave; manual saves are
   preserved and backed up first. Cancel closes the dialog and touches nothing.
2. Confirm runs the host operation `newGamePlus`:
   - captures the player's progression from the active campaign, or from the
     automatic save (or the newest manual save if there is no autosave);
   - copies the chapter selector (`chapters.json`, `chapters/`), the replay
     autosave, the replay campaign backup, the automatic save and every manual
     save slot into `ngplus-backup/<timestamp>/` with a `backup.json` manifest;
   - resets the chapter selector (`unlockedChapters`, `chapters.json`,
     `chapters/*`, `replay-autosave/*`) and the replay campaign backup;
   - leaves manual saves untouched and boots a fresh game.
3. The transferred progression is applied when the fresh campaign reaches its
   first stable Prologue frame. It consists of the four party records
   (`0xB5AC0`, 4 × `0xC8`: level, EXP, HP/SP, stats, learned skills and
   equipment), the class skill tables (`0xB0310..0xB46F8`) and the wallet,
   refund points and item/equipment inventory block (`0xB83E8`, `0x168`).
   Story state and the chapter counter come from the new game, so the campaign
   restarts at the Prologue. At that moment the Prologue start snapshot and the
   automatic save are written with the carried progression, keeping `Continue`
   consistent with the new run.
4. The progression is applied once; later frames do not overwrite it.

## Tests

- `tests/save_progress.cpp` covers: hidden-by-default refusal with no changes,
  backup creation, reset of `chapters.json`/snapshots/replay autosave, manual
  saves intact, progression preserved on the fresh Prologue start (party
  records, skill tables, wallet, inventory, second party member), consistent
  automatic save and one-shot transfer.
- `LondonRecompiled --smoke` covers: no button without the hidden flag, button
  with the flag, localized warning shown before confirming, Cancel closing the
  dialog without changing state, and pt-BR/en-US warning text (all locales
  must provide every New Game+ key).
