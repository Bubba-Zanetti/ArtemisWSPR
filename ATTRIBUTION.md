# Attribution

ArtemisWSPR is by K6XOZ, 2026. It is a combined work under the GNU General Public License, version 3 (`LICENSE`).
It is independent: none of the projects or people below endorse or support it.

## In this repository

| Part | From | Licence |
|---|---|---|
| `third_party/wsprd` | The WSPR decoder and encoder by Joe Taylor K1JT and Steven Franke K9AN, from [WSJT-X](https://sourceforge.net/p/wsjt/wsjtx/), in the minimal set by [Pavel Demin](https://github.com/pavel-demin/wsprd) (commit `8aa9030`). Modified in December 2026: see `PATCHES.md` there | GPL-3.0 |
| `third_party/wsprd/wspr_demodulation.*`, `wspr_noncoherent.*` | WSJT-X 3.3.0-beta13, unmodified | GPL-3.0 |
| `third_party/wsprd/pffft.*` | PFFFT by Julien Pommier, based on FFTPACK | FFTPACK licence, in the file |
| `src/compat/osdwspr.c` | Translated to C in December 2026 from WSJT-X's `osdwspr.f90` and `indexx.f90` | GPL-3.0 |
| `patches/artemissdr-nxt.patch` | A change to ArtemisSDR-NXT's `CMakeLists.txt` | GPL-3.0 |

## Used when building, and included in the program

| Part | From | Licence |
|---|---|---|
| SunSDR2 DX and Hermes-Lite 2 support | [ArtemisSDR-NXT](https://github.com/kk68/ArtemisSDR-NXT) by Kosta Kanchev K0KOZ, commit `2fa88ac` | GPL-3.0 |
| ANAN support (openHPSDR Protocol 2) | ArtemisSDR-NXT's ANAN link, same commit, ported from [NereusSDR](https://github.com/boydsoftprez/NereusSDR) by JJ Boyd KG4VCF and contributors (checked against commit `565334a`), itself a port of Thetis | GPL-3.0 |
| The program ArtemisSDR-NXT is based on | [AetherSDR](https://github.com/aethersdr/AetherSDR) by Jeremy KK7GWY and contributors | GPL-3.0 |
| Signal processing | [WDSP](https://github.com/TAPR/OpenHPSDR-wdsp) by Warren Pratt NR0V | GPL-2.0 or later |
| FFTW 3 | Matteo Frigo and Steven G. Johnson | GPL-2.0 or later |
| Qt 6.8 | The Qt Company and contributors | LGPL-3.0 |
| PortAudio, without ASIO | Ross Bencina, Phil Burk and contributors | MIT |

ArtemisSDR-NXT brings in further libraries. Its `THIRD_PARTY_LICENSES` file covers them, and is included in the zip with the licence texts.
ArtemisSDR-NXT also credits Thetis (Richard Samphire MW0LGE and the openHPSDR and PowerSDR community).
The ANAN power-reading figures in `src/engine/WsprBands.h` and the simulated ANAN in `src/engine/FakeAnan.h` follow the
bridge constants and packet layouts that Thetis, NereusSDR and ArtemisSDR-NXT use; no code was copied from them into this
repository.
Steinberg's ASIO and VST3 SDKs are not used or included.

## Services and names

Spots are sent to and read from [WSPRnet](https://www.wsprnet.org/), only when the operator chooses to.
SunSDR is a product of Expert Electronics. Hermes-Lite 2 is an open hardware project led by Steve Haynal KF7O.
ANAN is a product of Apache Labs.
Names are used only to say what this program works with.
