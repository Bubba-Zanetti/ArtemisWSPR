@echo off
REM ArtemisWSPR Milestone 4 regression: prove the engine's TRANSMIT chain
REM offline. The engine's own WsprEncoder + WsprToneGen synthesise a WSPR burst
REM for a known message, which is then decoded by wsprd. Recovering the message
REM means the bytes we would feed the transmitter are correct -- no radio keyed.
REM Exit 0 = pass.
setlocal enabledelayedexpansion
cd /d "%~dp0\.."

set ENGDIR=build-engine\artemiswspr-engine
set TXTEST=%ENGDIR%\wspr-tx-selftest.exe
set WSPRD=%ENGDIR%\wsprd.exe
set WORK=build-engine\selftest-work-tx
if not exist "%TXTEST%" ( echo MISSING %TXTEST% & exit /b 2 )
if not exist "%WSPRD%"  ( echo MISSING %WSPRD%  & exit /b 2 )
if not exist "%WORK%" mkdir "%WORK%"

REM The last one is only readable because the one before it named the station.
for %%M in ("VK3ABC QF22 23" "VK/W1ABC 30" "<VK/W1ABC> QF22LC 30") do (
    "%TXTEST%" "%WSPRD%" "%WORK%" %%M
    set RC=!errorlevel!
    if not "!RC!"=="0" ( echo FAIL: tx self-test exit !RC! & exit /b !RC! )
    echo PASS: TX chain round-tripped %%M
)
exit /b 0
