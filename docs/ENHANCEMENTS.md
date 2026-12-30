# Enhancement list

Ideas to consider for 0.8 and later. Nothing here is promised or started. When one is finished, move it to
`RELEASE-NOTES.md`.

## To consider for 0.8

### Suggest a frequency correction

After **Refresh** in the WSPRnet spots panel, compare the frequency sent with the frequencies reported, and suggest a
value for **Settings > Frequency correction**.

- Use the median, counting each reporting station once.
- Say nothing until there is enough to go on. Starting point: 3 transmissions, 20 stations that broadly agree, and an
  error over 0.3 ppm.
- Offer **Apply** and **Ignore**. Never change it silently, because it moves the transmit frequency.
- Remember which correction was in use for each transmission, so that an error is not corrected twice.
- Needs the separate correction for each radio, below.

### Separate frequency correction for each radio

There is one value now, so changing radio carries over the wrong correction.

### Record button

Recording exists only as a debugging option in **Settings > Logging**.

- A Record button on the main window.
- The band in the file name.
- Automatic clean-up of old recordings. They take about 80 MB an hour.

### Live audio to WSJT-X, for side-by-side testing

Send the receive audio to a chosen Windows sound device, so that WSJT-X can decode it through a virtual audio cable.

- Raise quiet audio first, as is done for the decoder.
- Receive only. ArtemisWSPR keeps control of the transmitter.
- WSJT-X would not follow band changes at first.
- Compare both decoders on the same recordings first. That may show this isn't needed.

## Smaller items

- A "Project page" button in About.
- A screenshot in the README, with a made-up call sign.
