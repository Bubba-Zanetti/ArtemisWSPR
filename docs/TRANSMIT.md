# How transmitting works

Status (2026-12-30): **used on the air with a SunSDR2 DX. With a Hermes-Lite 2 it has only been
tested against a simulated radio.** The first key must be into a dummy load, by the operator.

## What can key the radio

Only `WsprRxEngine::startSession()`, used by `beginTx()` (a WSPR transmission) and
`tuneTx()` (a 10 s steady tone), and only after `armTx()`, which the GUI calls when the
operator presses Enable TX and accepts the confirmation. Arming is never saved. A
disconnect, manual band change, radio error or failed transmission disarms. While armed,
the band, hop, call, grid, power, frequency and settings controls are locked. When band
hopping, it transmits only on the bands ticked for transmit in Settings and listed in the
confirmation; none are ticked to begin with.

`WsprTxSession` meters the audio out in real time (the SunSDR queue holds about 650 ms, the
HL2 queue 250 ms, and both drop audio when full) and guarantees an unkey on every way out:
finished, stopped, late, stalled for a second, 115 s limit, or destroyed. After a shorter
stall it skips what was missed, so the rest stays in step. The engine also stops if the
radio stops taking audio, or reports more than twice the set power + 3 W for a second.

## Hermes-Lite 2

- Power 0.2, 0.5, 1, 2 or 5 W, nominal. The drive register has only 16 steps and does not go
  low enough, so drive stays at full and the audio level sets the power (`wsprTxLevel()`).
  The audio is marked "client leveled", or the backend's ALC would raise it back to full.
- 5 W is taken as full output. The radio's power reading is an uncalibrated reference
  curve, so check with a wattmeter. The log says so if the reading is far from the setting.
- SWR is shown. A transmission stops if it stays above 3 for 3 seconds; tuning does not,
  because that is when an antenna tuner is being adjusted.
- The backend selects the N2ADR low-pass filter for the band. It cannot tell whether a
  filter board is fitted.

## Limits

- Bands and licence classes: `wsprTxBands()` in `WsprBands.h`, from F2023L01648 Schedule 2.
- SunSDR: power 1, 2, 5 or 10 W. One backend percent is one *nominal* watt; the message reports
  that figure in dBm. Check it with a wattmeter.
- SunSDR: no SWR reading, because the backend does not publish one. Output is the A2 connector, the same one HF receive uses by default.
- The amber waterfall trace is the audio sent to the radio, not a measurement of RF.
- If the app crashes or the PC hangs while keyed, what the radio does is unknown.

## Tests (no radio)

    tests\run-all.ps1              all of these at once, about 4 minutes
    tests\hl2-selftest.cmd         HL2 backend against a simulated radio
    tests\txsession-selftest.cmd   keying, pacing, faults, then wsprd decodes the result
    tests\tx-selftest.cmd          all three message types, encoder + tone generator round trip
    tests\sched-selftest.cmd       automatic TX share and band hopping
    tests\upload-selftest.cmd      wsprnet reports, against a local server

## First key, at the bench

(For the HL2, see [the quick start](QUICKSTART.md).)

1. Move the A2 cable to a dummy load, ideally through a wattmeter.
2. Connect, 1 W, Auto TX off, Enable TX, TX next cycle.
3. Try STOP TX part way through; check that the radio drops out of transmit. Do the same
   with Tune.
4. Let one run to the end. Compare the wattmeter with the power in the log.
5. If possible decode it on another receiver to confirm the frequency and timing.