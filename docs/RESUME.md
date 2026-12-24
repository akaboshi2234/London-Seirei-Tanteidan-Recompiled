# Launcher Resume button

When the launcher opens on the home page and the profile has saved progress,
the main button is **Retomar** (pt-BR; *Resume* in English, `tr("resume")`,
localized in all ten locales). It loads the most recent valid save straight
into the game. Without saved progress the button is hidden and the main button
stays **Jogar** (*Play*); manual slots and chapters remain available from the
Saved games and Chapters pages.

Saved progress is detected from the save files, not from the running-session
flag:

- automatic slot (slot 0, written by the game on area/battle changes);
- replay campaign backup (`campaign`, saved while replaying a chapter);
- manual slots 1–6;
- PS1 memory card saves (`card1.mcd`/`card2.mcd`), when memory card mode is on.

Selection order:

1. newest of the automatic slot and the campaign backup, by file timestamp;
2. if neither exists, the newest valid manual slot (1–6);
3. if only the memory card has saves, the button still appears and starts the
   game on the title screen, where the game's own Load menu reads the card.

The host reports `slotsValid`, `campaignValid` and `campaignStamp` in the
launcher status. A slot is valid only when its header and MAC verify (main
file, or the previous copy when the latest write was interrupted); invalid
saves are ignored and never offered by Resume. Verification results are cached
by path, size and modification time. Invalid or corrupt saves still show in
the Saved games page as before.

The Retomar button shows the latest save stamp (for example
`Retomar    2026-12-23 21:00`) or `save no cartão de memória` when the only
save is on the card. Returning from the game with Esc refreshes the status and
memory card list, so saves made in-game (including automatic saves) are picked
up immediately. Saves, slots, campaign replay and New Game+ are unchanged.

| Saved progress | No saved progress |
| --- | --- |
| ![Home with Retomar](screenshots/launcher-home-resume-pt-BR.png) | ![Home without saves](screenshots/launcher-home-new-pt-BR.png) |

Smoke checks selection rules (automatic/campaign newest, manual fallback,
invalid autosave, memory card on/off), renders both home states in pt-BR and
writes `generated/ui-home-resume-pt-BR.bmp` and
`generated/ui-home-new-pt-BR.bmp`; at the first frame it also checks that the
Retomar visibility matches the actual test-profile save state. `tests/save_progress.cpp`
checks `slotsValid`, `campaignStamp` and `campaignValid` in status, including a
corrupt campaign backup.
