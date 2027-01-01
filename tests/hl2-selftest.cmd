@echo off
REM Offline: HL2 transmit against a simulated radio on this PC (127.0.0.1). No real
REM radio involved. tune = 1 min, swr, rx and wspr = up to 4 min each, slowstart = 30 s.
REM slowstart: a radio slow to start streaming is asked again. Exit 0 = pass.
setlocal
cd /d "%~dp0\.."
set ENGDIR=build-engine\artemiswspr-engine
set MODE=%1
if "%MODE%"=="" set MODE=tune
set WORK=build-engine\hl2-work-%MODE%
if not exist "%ENGDIR%\wspr-hl2-selftest.exe" ( echo MISSING test exe & exit /b 2 )
if not exist "%WORK%" mkdir "%WORK%"
"%ENGDIR%\wspr-hl2-selftest.exe" "%ENGDIR%\wsprd.exe" "%WORK%" %MODE%
exit /b %errorlevel%
