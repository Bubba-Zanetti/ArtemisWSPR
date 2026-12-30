@echo off
REM Offline: the window's band list and status bar against a simulated radio on this PC
REM (127.0.0.1), through hopping and band changes. Up to 3 minutes. Exit 0 = pass.
setlocal
cd /d "%~dp0\.."
set ENGDIR=build-engine\artemiswspr-engine
set WORK=build-engine\band-work
if not exist "%ENGDIR%\wspr-band-selftest.exe" ( echo MISSING test exe & exit /b 2 )
if not exist "%WORK%" mkdir "%WORK%"
"%ENGDIR%\wspr-band-selftest.exe" "%WORK%"
exit /b %errorlevel%
