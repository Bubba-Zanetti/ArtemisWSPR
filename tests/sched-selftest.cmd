@echo off
REM ArtemisWSPR Milestone 4 regression: the TX scheduler (slot TX-fraction and
REM band-hop logic). Pure logic, no radio. Exit 0 = all checks pass.
setlocal
cd /d "%~dp0\.."
set SCHED=build-engine\artemiswspr-engine\wspr-sched-selftest.exe
if not exist "%SCHED%" ( echo MISSING %SCHED% & exit /b 2 )
"%SCHED%"
exit /b %errorlevel%
