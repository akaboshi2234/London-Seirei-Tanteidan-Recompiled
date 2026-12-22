# Chapter list and selector

The game has **20 chapter indices, 0..19**. Index **0 is the Prologue**; indices
**1..19 are Chapters 1..19**. There is no separate Chapter 20: the launcher's
old "Chapter 1..Chapter 20" list was shifted by one and omitted the Prologue.

## Evidence

- The Japanese disc (SLPS-01787, `original.iso`) contains exactly 20 chapter
  script files, `S/00` through `S/19`, plus 20 chapter title cards,
  `T/00T.TIM` through `T/19T.TIM` (`bsdtar -tf original.iso`). `S/00` is only
  30,720 bytes (the short Prologue), while `S/01`..`S/19` are each about 1 MB.
- The game keeps the chapter number in a 16-bit RAM counter at `0xaa840`
  (`chapterValue()` in `host.cpp`). The confirmed range is 0..19 and 0 is the
  Prologue; the chapter transition logic unlocks the old index and snapshots
  the new one using that value.
- External walkthroughs agree on 20 numbered entries when the Prologue is
  counted first (they list "Prologue: Birth of the Boy Detective" followed by
  Chapter 1, 怪人からの挑戦状); the count of nineteen episodes excludes it.
- `chapters.json` (`schema: london-chapters-v1`) and `chapters/<index>/`
  snapshots already store the raw 0..19 index. Existing files remain valid and
  need no migration.

## Launcher selector

The Chapters page is localized through `locales/*.json`: index 0 displays
"Prólogo" (pt-BR) / "Prologue" (en-US), and indices 1..19 display
"Capítulo N" / "Chapter N". Status suffixes (locked, snapshot missing,
replaying), the replay banner ("Rejogando o prólogo" when index 0, otherwise
"Rejogando capítulo N"), the Resume main campaign button and the campaign note
all come from the same locale files.

Launcher smoke checks the Prologue/Chapter labels and replay banner in en-US
and pt-BR and saves `generated/ui-chapters-pt-BR.bmp`. The native
`tests/save_progress.cpp` integration test unlocks and replays both the first
index (0) and the last index (19), rejects index 20, keeps manual saves 1–6
isolated from the automatic slot (slot 0 is read-only for manual saves and
still loadable) and checks that area/battle autosaves never touch manual slots.
