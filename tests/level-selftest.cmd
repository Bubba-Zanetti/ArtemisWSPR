@echo off
REM ArtemisWSPR regression: SunSDR transmit level, no radio involved. Exit 0 = all checks pass.
setlocal
cd /d "%~dp0\.."
set T=build-engine\artemiswspr-engine\wspr-level-selftest.exe
if not exist "%T%" ( echo MISSING %T% & exit /b 2 )
"%T%"
exit /b %errorlevel%
