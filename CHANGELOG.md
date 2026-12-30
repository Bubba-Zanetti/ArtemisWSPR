# Changes

For each new version, raise the numbers at the top of `src/engine/CMakeLists.txt` and add an entry here.
The title bar, About page, exe details, zip name and WSPRnet reports all take the number from there.

## 0.7 (2026-12-31)

- Hears far more weak stations. The audio from a quiet band was too low for the file given to the decoder, which
  got mostly silence and found only strong stations. The waterfall was not affected. All earlier versions have this fault.
- The line at the bottom of the window now follows every band change, and when hopping is turned off. Before, it
  could go on showing the last band hopped to. The radio itself was on the right band.

## 0.6 (2026-12-30)

- Version number in the title bar and log. Earlier copies show none.
- About button: what the app is for, and who made it.
- Power calibration from the radio's own reading, for SunSDR2 DX and Hermes-Lite 2.
- WSPRnet spots panel, which opens and closes at the right of the window.
- Dial frequencies in the band list.
