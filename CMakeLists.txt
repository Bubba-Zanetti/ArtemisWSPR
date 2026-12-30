cmake_minimum_required(VERSION 3.21)
project(ArtemisWSPR LANGUAGES C CXX)

# ArtemisWSPR — a standalone WSPR transceiver that reuses the ArtemisSDR-NXT
# radio backends (SunSDR2 DX, Hermes Lite 2) behind a WSPR-only engine.
#
# THIS top-level project builds only the vendored WSPR decoder/encoder (plain
# C, no Qt, no Artemis). It is what `build-decoder.cmd` / CTest use and can be
# built on any machine.
#
# The live-RX ENGINE (src/engine) links the Artemis engine library
# `aethercore`. Because Artemis's own CMake is written as a top-level project
# (it uses ${CMAKE_SOURCE_DIR} throughout), the engine is NOT built by adding
# Artemis as a subdirectory here; instead Artemis is configured as the
# top-level project and src/engine is injected into that build. See
# build-engine.cmd and docs/BUILDING.md.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Vendored WSPR decoder/encoder (GPLv3, C-only, MSVC-ported).
# See third_party/wsprd/PATCHES.md.
# ---------------------------------------------------------------------------
set(WSPRD third_party/wsprd)
set(WSPRD_COMMON
    ${WSPRD}/wsprd_utils.c ${WSPRD}/wsprsim_utils.c ${WSPRD}/tab.c
    ${WSPRD}/fano.c ${WSPRD}/jelinek.c ${WSPRD}/nhash.c ${WSPRD}/pffft.c
    src/compat/getopt.c)

add_executable(wsprd ${WSPRD}/wsprd.c ${WSPRD}/wspr_demodulation.c ${WSPRD}/wspr_noncoherent.c ${WSPRD_COMMON} src/compat/osdwspr.c)
target_include_directories(wsprd PRIVATE src/compat)
target_compile_definitions(wsprd PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)

add_executable(wsprgen src/wsprgen.c ${WSPRD_COMMON})
target_include_directories(wsprgen PRIVATE src/compat ${WSPRD})
target_compile_definitions(wsprgen PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)

# wsprd keeps large working arrays on the stack (Linux 8 MB assumption); MSVC's
# 1 MB default overflows. See PATCHES.md §3.
if(MSVC)
    target_link_options(wsprd   PRIVATE /STACK:16777216)
    target_link_options(wsprgen PRIVATE /STACK:16777216)
endif()
