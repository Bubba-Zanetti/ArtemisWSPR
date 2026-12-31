@echo off
REM Offline: ANAN (G2, G2-1K, 7000DLE, 8000DLE) receive and transmit against a simulated
REM radio on this PC (127.0.0.1). No real radio involved. tune, cal, meter and over =
REM 1 to 2 min; swr, rx and wspr = up to 4 min each. Exit 0 = pass.
setlocal
cd /d "%~dp0\.."
set ENGDIR=build-engine\artemiswspr-engine
set MODE=%1
if "%MODE%"=="" set MODE=tune
set WORK=build-engine\anan-work-%MODE%
if not exist "%ENGDIR%\wspr-anan-selftest.exe" ( echo MISSING test exe & exit /b 2 )
if not exist "%WORK%" mkdir "%WORK%"
"%ENGDIR%\wspr-anan-selftest.exe" "%ENGDIR%\wsprd.exe" "%WORK%" %MODE%
exit /b %errorlevel%
