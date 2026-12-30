@echo off
REM Decode a WSPR .wav with the release decoder. Usage: run-decode.cmd <file.wav>
cd /d "%~dp0"
build\wsprd.exe %* > build\decode.log 2>&1
type build\decode.log
echo EXITCODE=%errorlevel%
