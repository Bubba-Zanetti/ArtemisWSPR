# How transmitting works

Status (2027-01-01): **used on the air with a SunSDR2 DX, and in limited testing with a
Hermes-Lite 2 and an ANAN-G2. The ANAN-G2-1K, 7000DLE and 8000DLE have been tested only
against a simulated radio.** The first key must be into a dummy load, by the operator.

## What can key the radio

Only `WsprRxEngine::startSession()`, used by `beginTx()` (a WSPR transmission) and
`tuneTx()` (a 10 s steady tone), and only after `armTx()`, which the GUI calls when the
operator presses Enable TX and accepts the confirmation. Arming is never saved. A
disconnect, manual band change, radio error or failed transmission disarms. While armed,
the band, hop, call, grid, power, frequency and settings controls are locked. When band
hopping, it transmits only on the bands ticked for transmit in Settings and listed in the
confirmation; none are ticked to begin with.

`WsprTxSession` meters the audio out in real time (the SunSDR queue holds about 650 ms, the
HL2 queue 250 ms and the ANAN queue 80 ms, and all drop audio when full) and guarantees an unkey on every way out:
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

## ANAN-G2, G2-1K, 7000DLE and 8000DLE

- Each is a radio of its own in Settings, using ArtemisSDR-NXT's ANAN link (openHPSDR
  Protocol 2), which was ported from NereusSDR.
- Power 1, 2, 5 or 10 W, nominal. The drive percent is worked out from the radio's rated
  power, as `100 * sqrt(watts / rated)`, and capped: 35 % on the G2 and 7000DLE, 30 % on the
  8000DLE and 12 % on the G2-1K. Calibration may move it no more than a factor of 1.4 either
  way, and never above the cap (`wsprTxLevel()`, `wsprPowerLimits()`).
- The rated power is set a little high on purpose, so the first setting on each band comes
  out low and calibration brings it up.
- Power and SWR come from the radio's own readings. The 8000DLE's power reading is
  multiplied by 1.5 for its different scale. Thetis notes that the G2-1K's reading may need
  a different scale too; that is not known yet, so the 12 % cap is what keeps it low.
- A transmission stops if SWR stays above 3 for 3 seconds, as on the HL2.
- Transmit is from ANT1, the socket the radio receives on by default.
- The audio is kept 60 ms ahead, inside the radio link's 80 ms queue.

## Limits

- Bands and licence classes: `wsprTxBands()` in `WsprBands.h`, from F2023L01648 Schedule 2.
- SunSDR: power 1, 2, 5 or 10 W. One backend percent is one *nominal* watt; the message reports
  that figure in dBm. Check it with a wattmeter.
- SunSDR: no SWR reading, because the backend does not publish one. Output is the A2 connector, the same one HF receive uses by default.
- The amber waterfall trace is the audio sent to the radio, not a measurement of RF.
- If the app crashes or the PC hangs while keyed, what the radio does is unknown.

## Tests (no radio)

    tests\run-all.ps1              all of these at once, about 4 minutes
    tests\hl2-selftest.cmd         HL2 backend against a simulated radio: tune, cal, swr, rx,
                                   wspr, slowstart (a radio slow to start streaming)
    tests\anan-selftest.cmd        ANAN backend against a simulated radio: tune, cal, meter,
                                   over (far too much power), swr, rx, wspr
    tests\txsession-selftest.cmd   keying, pacing, faults, then wsprd decodes the result
    tests\tx-selftest.cmd          all three message types, encoder + tone generator round trip
    tests\sched-selftest.cmd       automatic TX share and band hopping
    tests\upload-selftest.cmd      wsprnet reports, against a local server

## First key, at the bench

(For the HL2, see [the quick start](QUICKSTART.md). For an ANAN, use ANT1 in place of A2.)

1. Move the A2 cable to a dummy load, ideally through a wattmeter.
2. Connect, 1 W, Auto TX off, Enable TX, TX next cycle.
3. Try STOP TX part way through; check that the radio drops out of transmit. Do the same
   with Tune.
4. Let one run to the end. Compare the wattmeter with the power in the log.
5. If possible decode it on another receiver to confirm the frequency and timing.