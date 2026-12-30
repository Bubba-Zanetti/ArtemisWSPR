@echo off
REM ArtemisWSPR regression: WSPRnet spot search, against a server the test runs on this
REM computer. Nothing is sent to wsprnet. Exit 0 = all checks pass.
setlocal
cd /d "%~dp0\.."
set T=build-engine\artemiswspr-engine\wspr-query-selftest.exe
if not exist "%T%" ( echo MISSING %T% & exit /b 2 )
"%T%"
exit /b %errorlevel%
