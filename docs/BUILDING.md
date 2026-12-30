# Building

For 64-bit Windows, with:

- Visual Studio 2022 Build Tools (C++), CMake 3.21 or later, and Ninja
- Qt 6.8.3 for MSVC 2022 64-bit, with the Multimedia, SerialPort and WebSockets modules
- A copy of ArtemisSDR-NXT at the commit below, with one small patch

ArtemisWSPR takes its radio support from ArtemisSDR-NXT, and is built inside that project's own build.

## Get the source

```
git clone https://github.com/Bubba-Zanetti/ArtemisWSPR.git
git clone https://github.com/kk68/ArtemisSDR-NXT.git
cd ArtemisSDR-NXT
git checkout 2fa88ac99d9e81b5958b6c1299611618d831687e
git apply --ignore-whitespace ..\ArtemisWSPR\patches\artemissdr-nxt.patch
```

The patch changes only `CMakeLists.txt`, and does nothing unless ArtemisWSPR is being built:

- It adds `src/engine` to the end of the build.
- It switches off PortAudio's ASIO support, so Steinberg's ASIO SDK isn't needed or included.

The build also puts a do-nothing `third_party/hidapi/lib/hidapi.lib` in the ArtemisSDR-NXT folder if there
isn't one, because this app doesn't use USB controllers. Delete it before building ArtemisSDR-NXT itself there.

## Build

If your tools aren't where `paths.cmd` expects, create `local-paths.cmd` beside it with your own `set` lines. Then:

```
build-engine.cmd          the decoder, then everything else
build-engine.cmd build    only what changed since
```

The app is `build-engine\artemiswspr-engine\artemis-wspr-gui.exe`. `artemis-wspr.exe`, beside it, is a
command-line receiver. `package.ps1` makes a zip that runs on another PC.

## Test

`tests\run-all.ps1` runs every offline test at once, in about 4 minutes. No radio is needed, and none is contacted:
the Hermes-Lite 2 tests use a simulated radio on this computer. Run `build-wsprgen.cmd` once first.

`python tests\decoder_compare.py` compares the decoder with an installed WSJT-X. Run `build-wsprband.cmd` once first.

## Layout

| Folder | Contents |
|---|---|
| `src/engine` | Receive, transmit, scheduling and WSPRnet, with their tests (`*SelfTest.cpp`) |
| `src/engine/gui` | The window |
| `src/compat` | What the decoder needs to build with MSVC, including its OSD stage in C |
| `third_party/wsprd` | WSPR decoder and encoder. `PATCHES.md` lists the changes |
| `compat-stubs` | Do-nothing stand-ins for USB controllers and ASIO |
| `patches` | The change to ArtemisSDR-NXT |
| `tests` | Test scripts |

For each new version, raise the number at the top of `src/engine/CMakeLists.txt` and add a section to the top of
`RELEASE-NOTES.md`. `package.ps1` stops if the version has no section there. The title bar, About page, exe details,
zip name and WSPRnet reports all take the number from `CMakeLists.txt`.
