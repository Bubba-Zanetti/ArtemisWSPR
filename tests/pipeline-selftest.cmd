@echo off
REM ArtemisWSPR Milestone 2 regression test: drive the live-RX software path
REM WITHOUT a radio. A known WSPR message is synthesised at 12 kHz, upsampled to
REM the backend's 24 kHz slice-audio rate, then pushed through the real
REM WsprSlotBuffer (24k->12k decimating FIR + slot accumulation) and
REM WsprDecodeJob (WAV writer + wsprd + stdout parser) that WsprRxEngine uses
REM live. Recovering the message proves every M2 code path except the SunSDR/HL2
REM socket I/O itself. Exit 0 = pass.
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

set ENGDIR=build-engine\artemiswspr-engine
set SELFTEST=%ENGDIR%\wspr-pipe-selftest.exe
set WSPRD=%ENGDIR%\wsprd.exe
if not exist build\wsprgen.exe ( echo MISSING build\wsprgen.exe       & exit /b 2 )
if not exist "%SELFTEST%"      ( echo MISSING %SELFTEST%              & exit /b 2 )
if not exist "%WSPRD%"         ( echo MISSING %WSPRD%                 & exit /b 2 )

set MSG=VK3ABC QF22 23
set CALL=VK3ABC
set WORK=build-engine\selftest-work
set WAV=%WORK%\pipe_%RANDOM%.wav
if not exist "%WORK%" mkdir "%WORK%"

build\wsprgen.exe "!MSG!" "!WAV!" 0.5 >nul || ( echo GEN FAILED & exit /b 1 )

REM At full level, then as quiet as a radio with AGC off on a quiet band.
for %%L in (1 0.000001) do (
    "%SELFTEST%" "!WAV!" "%WSPRD%" "%WORK%" "!CALL!" %%L
    set RC=!errorlevel!
    if not "!RC!"=="0" ( del /q "!WAV!" 2>nul & echo FAIL: pipeline self-test at level %%L, exit !RC! & exit /b !RC! )
)
del /q "!WAV!" 2>nul
if not "!RC!"=="0" ( echo FAIL: pipeline self-test exit !RC! & exit /b !RC! )
echo PASS: live pipeline decoded "!MSG!"
exit /b 0
