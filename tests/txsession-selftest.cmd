@echo off
REM Offline: keying, audio pacing and unkeying against a simulated radio, then
REM decode of the simulated on-air signal. No radio involved. Exit 0 = pass.
setlocal
cd /d "%~dp0\.."
set ENGDIR=build-engine\artemiswspr-engine
set WORK=build-engine\txsession-work
if not exist "%ENGDIR%\wspr-txsession-selftest.exe" ( echo MISSING test exe & exit /b 2 )
if not exist "%WORK%" mkdir "%WORK%"
"%ENGDIR%\wspr-txsession-selftest.exe" "%ENGDIR%\wsprd.exe" "%WORK%" "VK3ABC QF22 30"
exit /b %errorlevel%
