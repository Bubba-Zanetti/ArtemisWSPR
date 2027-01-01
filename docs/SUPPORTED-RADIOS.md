# Supported radios

ArtemisWSPR talks to each radio directly over the network, through the radio links in
[ArtemisSDR-NXT](https://github.com/kk68/ArtemisSDR-NXT) (commit `2fa88ac`). This page lists the radios it
supports now, and the ones that could be added from code that already exists in ArtemisSDR-NXT or
[NereusSDR](https://github.com/boydsoftprez/nereussdr) (commit `565334a`).

The work column is a rough guide to how much has to be written:

- **Small:** an existing ArtemisSDR-NXT radio link already does receive and transmit. ArtemisWSPR only needs to
  choose it, and gain power settings and a simulated-radio test for it.
- **Medium:** an existing link needs a change, or ArtemisWSPR needs new settings it doesn't have yet.
- **Large:** no link in ArtemisSDR-NXT can drive the radio, so one has to be ported from NereusSDR.

## Supported now

| Radio | How it connects | Receive | Transmit |
|---|---|---|---|
| SunSDR2 DX | Expert Electronics network protocol | Works on the air | Works on the air |
| Hermes-Lite 2 | openHPSDR Protocol 1 | Works on the air, limited testing | Works on the air, limited testing |
| ANAN-G2 (Saturn) | openHPSDR Protocol 2 | Working well in early testing | Working well in early testing. Drive is limited to 35 %. |

## Supported, not yet tried on a real radio

These use the same ArtemisSDR-NXT ANAN link as the G2, which was ported from NereusSDR. They have been tested only
against a simulated radio on the same computer, never a real one.

| Radio | How it connects | Notes |
|---|---|---|
| ANAN-G2-1K | openHPSDR Protocol 2 | Drive is limited to 12 %, so it can't reach full power. Thetis notes that this radio's power reading may need a different scale; if so, the reading and the calibration will be off, and the drive limit is what keeps the power down. |
| ANAN-7000DLE (Orion MkII) | openHPSDR Protocol 2 | Drive is limited to 35 %. |
| ANAN-8000DLE (Orion MkII) | openHPSDR Protocol 2 | Drive is limited to 30 %. Its power reading is corrected for the 8000DLE's own scale. |

For all four ANAN radios, the G2 included, transmit uses the ANT1 socket, and the first power setting on each band is a cautious guess that the
calibration then corrects. In the simulated tests on Linux, the radio link's own transmit processing put about 30 very
short dips (a quarter of a millisecond each) into a two-minute transmission, and many more when the computer was busy.
They come from the older WDSP copy in ArtemisSDR-NXT, not from NereusSDR. wsprd still decoded it well. It isn't known
whether the same happens on Windows; `tests\anan-selftest.cmd wspr` counts them.

## Could be added

| Radio | How it connects | Receive and transmit | Work | Notes |
|---|---|---|---|---|
| ANAN-100D (Angelia), ANAN-200D (Orion) | openHPSDR Protocol 2, with Protocol 2 firmware | Both | Medium | Same link, but these radios need the high-pass filter settings in place of the band-pass ones. ArtemisSDR-NXT has that table but doesn't use it yet, so ArtemisWSPR's patch to ArtemisSDR-NXT would switch it on. |
| ANAN-100D, ANAN-200D | openHPSDR Protocol 1 firmware | Both | Large | Needs a Protocol 1 ANAN link, as below. |
| ANAN-10, ANAN-10E, ANAN-100, ANAN-100B (Hermes, Hermes II) | openHPSDR Protocol 1 | Both | Large | ArtemisSDR-NXT's Protocol 1 link is the Hermes-Lite 2 one, which has no Alex filter control. NereusSDR's standard Protocol 1 code would be ported. |
| ANAN-G2E (Hermes C10) | openHPSDR Protocol 2 | Both | Large | Receives like a Hermes, not like a G2, so it needs NereusSDR's Hermes Protocol 2 layout, which ArtemisSDR-NXT doesn't have. |
| Anvelina Pro 3 | openHPSDR Protocol 1 in NereusSDR | Both | Large | NereusSDR drives it with its own Protocol 1 code. If it runs Protocol 2 firmware, the G2 link might serve, but that isn't checked. |
| openHPSDR Metis, Hermes, Angelia, Orion, Orion MkII kits | As the ANAN radios on the same board | Both | As those rows | |
| Icom IC-705, IC-7300MK2 | Icom network protocol (RS-BA1), over LAN or WLAN | Both | Medium | ArtemisSDR-NXT has a receive and transmit link, checked against these two radios' own CI-V guides. The radio makes the signal from audio, so the power setting works differently from the radios above. |
| Icom IC-9700, IC-7610, IC-785x, IC-905 | Icom network protocol (RS-BA1) | Both | Medium | Same link, but its settings for these radios aren't checked against their guides yet. The original IC-7300 has no network port, so this link can't reach it. |
| FlexRadio 6000 and 8000 series | SmartSDR | Both | Large | ArtemisSDR-NXT's Flex link depends on parts of the ArtemisSDR-NXT program that ArtemisWSPR doesn't build. |
| Red Pitaya | openHPSDR Protocol 1 | | | NereusSDR has only a placeholder, so there is no code to use. |

None of the radios under "Could be added" has been tried with ArtemisWSPR, even against a simulated radio.
