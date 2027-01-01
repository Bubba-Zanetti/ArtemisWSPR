# Release notes

What changed in each version of ArtemisWSPR, newest first. The version you are running is in the title bar and
under **About**.

## 0.9 (not released yet)

**New**

- ANAN radios, through ArtemisSDR-NXT's ANAN link, which was ported from NereusSDR and Thetis. Choose the model in
  Settings and type its IP address.
  - **ANAN-G2:** working well in early testing on a real radio.
  - **ANAN-G2-1K, 7000DLE and 8000DLE:** tested only against a simulated radio.
  - Transmit uses the ANT1 socket. Drive is limited to 35 % on the G2 and 7000DLE, 30 % on the 8000DLE and 12 % on the
    G2-1K, and the power calibration corrects the first setting on each band.
- A [list of supported radios](docs/SUPPORTED-RADIOS.md), and of the radios that could be added.

**Fixed**

- **Hermes-Lite 2:** "no IQ stream from the radio within 2000 ms of start" no longer stops the program straight away.
  When the radio is slow to start sending, ArtemisWSPR asks it again, up to two more times, and says so in the log. The
  error is shown only if all three tries fail. Before, you had to disconnect and connect again by hand.
- Building from source works when a folder name has a space in it.

**Known limits**

- The ANAN-G2 has had only early testing on a real radio. Its power calibration has been tested only with a simulated
  radio.
- The G2-1K's power reading may need a different scale, as Thetis notes. If so, its reading and calibration will be off;
  the 12 % drive limit keeps its power low.
- In the simulated tests on Linux, the ANAN transmit processing put very short dips into the signal, many more when the
  computer was busy. wsprd still decoded it. Whether this happens on Windows isn't known.
- The Hermes-Lite 2 retry has been tested only with a simulated radio that is slow to start.
- Tested mostly on Windows 11, with limited testing on Windows 10.

## 0.8 (2026-12-31)

**New**

- Receive passband shown in green on the waterfall's frequency scale. Drag either edge to change it, or double-click
  to go back to 1300 to 1700 Hz. It turns amber if it cuts into the part where the stations are.
- Decoded stations are named on the waterfall, over their traces.
- The waterfall holds about 6 minutes instead of 2, with a line and UTC time at the start of each cycle.
- "Zoom to the WSPR window" shows only the part where the stations are.
- About has **Report a bug**, **Request a feature** and **Copy diagnostics**. The first two open a form on GitHub in
  the browser. Diagnostics leave out your call, grid, radio address and folder names. After an error, a **Report this**
  button appears at the bottom of the window.
- The transmit frequency is shown beside the power the radio reports, while transmitting and in the log afterwards.
- The two-minute cycle clock is grey until the radio connects, and says it is running from the PC's clock and to
  press Connect.
- A tray icon shows the state: green while receiving, red while transmitting, amber for Tune, grey when not connected.
  Point at it for the band and last station. Its menu can open the window, turn off transmit, switch hopping and quit.
- The taskbar button fills up over each two-minute cycle, in red while transmitting.
- A mini window, always on top, appears when the program is minimized. It has the cycle, band, last four stations and a
  button to stop transmitting. To turn it off, use Settings or the tray menu.
- Optional pop-up for a new station beyond a distance you choose. It is off until you turn it on in Settings.
- Optional detailed debug log, under **Settings > Logging**: tuning sums, settings changes, the level of each recording,
  slot timing, the PC clock and radio messages. One file a day, kept for a week on your computer. When it is on, Copy
  diagnostics includes its latest lines.
- Help when you point at something. It follows what the program is doing: for example, it says why a grey button can't be
  used, and on the waterfall it names the station or frequency under the mouse.
- A new quick start guide for both radios. Press **F1**, or choose **About > Quick start**.

**Changed**

- **Frequency correction** applies as soon as you press OK, without reconnecting. Settings shows it in Hz too, so that a
  slipped decimal point is easy to see.
- **DT** now uses the middle value of every station decoded in the last 10 minutes, instead of only the last one, so one
  station with a wrong clock doesn't raise a false alarm. Under 1 second is "good" (was 2), and 2 or more is "check clock"
  (was 4).
- The log says when the transmit frequency was picked at random. It is picked each time you press Enable TX, unless you
  set one.

**Known limits**

- Most of what is new has been tested with a simulated radio, not yet on a real one. That includes the frequency
  correction change, and how well the call signs line up with their traces.
- Hermes-Lite 2 has had limited testing on a real radio, with good results on receive and transmit. Its power
  calibration has been tested only with a simulated radio.
- Tested mostly on Windows 11, with limited testing on Windows 10.

## 0.7 (2026-12-31)

Not released separately. These changes are in 0.8.

**Fixed**

- Weak stations were missed, and a quiet band could show none at all. The recording given to the decoder was too
  quiet, so weak signals were lost. The waterfall was not affected, so the band could look normal. Every earlier
  version has this fault.
- The line at the bottom of the window could go on showing the last band hopped to after hopping was turned off. It
  now follows every band change. The radio itself was on the right band.

**Known limits**

- The weak-station fix has been tested with made-up signals, not yet on a radio.
- Hermes-Lite 2 has been tested only with a simulated radio.
- Tested only on Windows 11.

## 0.6 (2026-12-30)

The first public release.

**New**

- Version number in the title bar and log.
- About button: what the app is for, and who made it.
- Power calibration from the radio's own reading, for SunSDR2 DX and Hermes-Lite 2.
- WSPRnet spots panel, showing who heard you. It opens and closes at the right of the window.
- Dial frequencies in the band list.

**Known limits**

- Misses weak stations. Use 0.7 or later.

## Before 0.6 (2026-12-29 to 2026-12-30)

Test copies with no version number, never published. If the title bar shows no version, you have one of these.

- WSPR-2 receive and decoding, straight from the radio over the network.
- The window: waterfall with WSPR signals in red, two-minute cycle clock, and a table of stations heard.
- Transmit, with power setting, Tune, TX next cycle and automatic transmit in a chosen share of cycles.
- Band hopping, and optional reporting to WSPRnet.
- SunSDR2 DX support, and Hermes-Lite 2 support tested with a simulated radio.
