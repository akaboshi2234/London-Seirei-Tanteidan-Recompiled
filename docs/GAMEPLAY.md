# Windows gameplay options

Open Settings → Gameplay. Both settings apply immediately and persist in launcher.json independently of save slots. Modern sets 2x XP and 50% random encounters. Classic restores 1x and 100%. Editing either value switches to Custom, which remembers both settings.

- Experience gained (xpBonus 0–3) selects 1×, 1.5×, 2× or 2.5×. Positive battle awards round up to whole points per recipient. Existing experience is unchanged.
- Random encounters (encounterRate 0–2) selects original frequency, half probability per eligible check, or disabled. This does not end a battle already in progress.

## Implementation and verification

Both verified editions use the same instructions. The adjustment at 0x80022608 modifies only the award in the addition before the store and level check. The random field script at 0x80032538 uses a 0–100 roll and a skip condition at 0x80032568. The half setting uses the parity of the quotient of the same random word divided by 101. This keeps one of every two buckets without consuming an extra RNG value. The scripted battle path bypasses this check. No option fields are serialized into the guest CPU.

Run python -m scripts.check_gameplay build-fast/win-en after rebuilding both modules. Launcher.cmd --smoke checks persistence. Launcher.cmd --verify checks default replay and restore. The local sewer and story battle fixtures are private.
