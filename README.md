# ArtemisWSPR

A WSPR transceiver for Windows by K6XOZ, for the SunSDR2 DX, Hermes-Lite 2 and ANAN-G2. It talks to the radio directly over the
network, so there is no sound cable, virtual audio device or other radio program to set up.

It is an independent program, not an official WSJT-X, WSPRnet or ArtemisSDR-NXT one.

**This is an early test version.** Where it stands at version 0.9:

| | SunSDR2 DX | Hermes-Lite 2 | ANAN-G2 |
|---|---|---|---|
| Receive | Works on the air | Works on the air, in limited testing | Working well in early testing on a real radio |
| Transmit | Works on the air, heard over 14,000 km away at about 1 W | Works on the air, in limited testing | Working well in early testing on a real radio |
| Power calibration | Tested only with simulated readings | Tested only with a simulated radio | Tested only with a simulated radio |

The ANAN-G2-1K, 7000DLE and 8000DLE use the same link as the G2, but have been tested only against a simulated radio.
[Supported radios](docs/SUPPORTED-RADIOS.md) lists them, and the radios that could be added.

## Download

Get `ArtemisWSPR-0.9-win-x64.zip` from the [Releases](https://github.com/Bubba-Zanetti/ArtemisWSPR/releases) page.
It is for 64-bit Windows 10 or 11, and has been used on both. Unzip the whole folder and run
`artemis-wspr-gui.exe`; there is nothing to install.

Windows may warn that the program is from an unknown publisher, because it isn't code-signed. Choose
**More info**, then **Run anyway**.

[Release notes](RELEASE-NOTES.md) list what changed in each version.

## What it does

- Receives and decodes WSPR-2, with a waterfall, a cycle clock, and distance and direction for each station
- Transmits in a chosen share of cycles, or once on request, with a 10 second tune tone
- Corrects its power from the radio's own reading
- Hops between bands, with separate lists for receive and transmit
- Reports what you hear to WSPRnet, if you turn that on
- Shows who heard you, in a panel that searches the WSPRnet database

It does not do WSPR-15 or FST4W.

## Transmitting

**You need an amateur licence that covers the band and power, and you are responsible for what is sent.** The band
limits built in are for Australia; check your own.

- Make the first transmission into a dummy load, and check that the radio stops when told to.
- A Hermes-Lite 2 needs its low-pass filter board before it goes on an antenna.
- An ANAN transmits from ANT1. Its first power setting is kept low until calibration has seen the radio's reading.
- Power figures come from the radio's own meter, which is approximate.
- Transmit is always off when the program starts. [How transmitting works](docs/TRANSMIT.md) covers the safety stops.

## Getting started

The [quick start guide](docs/QUICKSTART.md) goes through a first session with either radio. The program shows it too:
press **F1**.

The PC clock must be right to within about a second. If Windows doesn't keep it that close, use **one** of these free
programs, not two together:

- [Dimension 4](http://www.thinkman.com/dimension4/)
- [Meinberg NTP](https://www.meinbergglobal.com/english/sw/ntp.htm)
- [BktTimeSync](https://www.maniaradio.it/en/bkttimesync.html)

The SunSDR2 DX needs firmware around 88. Firmware 99.27 encrypts its connection, and doesn't work.

To build it yourself, see [Building](docs/BUILDING.md).

## Reporting problems

Choose **About**, then **Report a bug** or **Request a feature**, or use the
[Issues](https://github.com/Bubba-Zanetti/ArtemisWSPR/issues) page. Reports are public and need a GitHub account.

## Privacy

Nothing is sent to the internet unless you ask. **Upload spots** sends your call, grid and what you heard to
wsprnet.org, and is off each time the program starts. The **WSPRnet spots** panel sends the call you search for.

## Licence and credits

Free software under the [GNU GPL, version 3](LICENSE), with no warranty.

The decoder is by Joe Taylor K1JT and Steven Franke K9AN, from WSJT-X. The radio support is from ArtemisSDR-NXT by
Kosta Kanchev K0KOZ, which is based on AetherSDR by Jeremy KK7GWY and contributors, with WDSP by Warren Pratt NR0V.
[ATTRIBUTION.md](ATTRIBUTION.md) has the full list.
