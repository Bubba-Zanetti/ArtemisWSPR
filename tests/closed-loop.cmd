@echo off
REM ArtemisWSPR Milestone 1 regression test: encode a known WSPR message,
REM decode it, and confirm the message round-trips. Exit 0 = pass.
setlocal enabledelayedexpansion
cd /d "%~dp0\.."
if not exist build\wsprgen.exe ( echo MISSING build\wsprgen.exe & exit /b 2 )
if not exist build\wsprd.exe   ( echo MISSING build\wsprd.exe   & exit /b 2 )

set MSG=K9AN EN50 33
set WAV=build\test_%RANDOM%_000000_0000.wav

build\wsprgen.exe "!MSG!" "!WAV!" >nul || ( echo GEN FAILED & exit /b 1 )
del /q wspr_spots.txt ALL_WSPR.TXT 2>nul
build\wsprd.exe "!WAV!" > build\test_decode.log 2>&1

findstr /c:"!MSG!" build\test_decode.log >nul
if errorlevel 1 (
  echo FAIL: "!MSG!" not found in decode output:
  type build\test_decode.log
  del /q "!WAV!" 2>nul
  exit /b 1
)
echo PASS: round-trip decoded "!MSG!"
type build\test_decode.log
del /q "!WAV!" 2>nul
exit /b 0
