# Gameplay and battle options

Open Settings → Gameplay. These settings apply immediately and persist in
`launcher.json` independently of save slots. Modern sets 2x XP and 50% random
encounters; Classic restores 1x and 100%. Editing either value switches to
Custom, which remembers both settings.

![Settings -> Gameplay in pt-BR](screenshots/launcher-gameplay-pt-br.png)

- Experience gained (xpBonus 0–3) selects 1×, 1.5×, 2× or 2.5×. Positive battle awards round up to whole points per recipient. Existing experience is unchanged.
- Random encounters (encounterRate 0–2) selects original frequency, half probability per eligible check, or disabled. This does not end a battle already in progress.
- Battle speed (battleSpeed 0–3) selects Normal (default), 2×, 4× or Instant. Only battle logic and animations are accelerated; music and sound effects keep their normal speed and pitch.
- Autobattle (autobattle, off by default) presses ○ automatically during battles, including the result screens, so turns resolve without repeated tapping.

## Implementation and verification

Both verified editions use the same instructions. The adjustment at 0x80022608 modifies only the award in the addition before the store and level check. The random field script at 0x80032538 uses a 0–100 roll and a skip condition at 0x80032568. The half setting uses the parity of the quotient of the same random word divided by 101. This keeps one of every two buckets without consuming an extra RNG value. The scripted battle path bypasses this check. No option fields are serialized into the guest CPU.

Run `python -m scripts.check_gameplay build-fast/win-en` after rebuilding both modules. `Launcher.cmd --smoke` checks persistence. `Launcher.cmd --verify` checks default replay and restore. The local sewer and story battle fixtures are private.

### Battle speed without changing the audio clock

The speed multiplier runs extra game frames only while battle mode 6 is
active. A displayed frame at 2× runs two game frames, 4× runs four, and Instant
runs up to 16 game frames capped at 80 ms per tick (about 0.8 s of visual battle
for a 13 s fight). The extra frames render nothing and mix no audio. They set
`battle_hold_audio(1)` in the runtime module, which skips the guest's per-vblank
sound update at `0x800826FC` (the function is byte-identical in the Japanese
and English executables). The host still mixes one 735-frame SPU tick on the
displayed frame, so the music sequencer and sound effects advance at exactly
1× while battle logic advances at the selected multiplier. This is separate
from the global F3 fast-forward and never changes audio speed.

Autobattle injects the ○ button mask (`0x20`) for two of every eight game
frames starting when mode 6 is entered and until the field returns. It works
with any speed, and every subtick still runs the pt-BR dialogue patch so texts
stay translated.

In the local battle fixture (private `qa_states`), music stays bit-identical
across speeds while the battle accelerates:

| Check | Normal | 2× | 4× | Instant |
| --- | --- | --- | --- | --- |
| Idle battle, 300 displayed frames: PCM SHA-256 (identical in all four) | `c951abe4…` | `c951abe4…` | `c951abe4…` | `c951abe4…` |
| Game frames behind those 300 displayed frames | 300 | 600 | 1200 | 4800 |
| Autobattle battle, displayed frames (EN) | 776 | 388 | 194 | 49 |
| Autobattle battle, displayed frames (pt-BR) | 777 | 389 | 195 | 49 |
| Autobattle battle, displayed frames (JP) | 900 | 450 | 225 | 57 |

All speeds finish with the same party HP/EXP and enemy state. Each displayed
frame always emits 735 stereo samples (220500 for 300 frames). `--smoke` checks
option persistence, the faithful defaults, all ten locale files and captures
the Gameplay tab; `--verify` checks option parsing and the module's
`battle_hold_audio` export. The deterministic local fixture harness is
`tools/dev/test_battle_speed.cpp` (run `check en|pt-BR|ja <fixture>` against a
private fixture profile; `japanify` re-signs a fixture for the Japanese
edition). The smoke and verify suites also exercise both editions end to end.
