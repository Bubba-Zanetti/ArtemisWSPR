@echo off
REM Build the vendored wsprd decoder (C only, including the OSD stage) with MSVC.
REM Output: build\wsprd.exe
setlocal
call "%~dp0paths.cmd"
call "%VCVARS%" x64 >nul
if errorlevel 1 ( echo vcvars failed & exit /b 1 )

cd /d "%~dp0"
if not exist build mkdir build

set W=third_party\wsprd
set SRC=%W%\wsprd.c %W%\wsprd_utils.c %W%\wsprsim_utils.c %W%\tab.c %W%\fano.c %W%\jelinek.c %W%\nhash.c %W%\pffft.c %W%\wspr_demodulation.c %W%\wspr_noncoherent.c src\compat\getopt.c src\compat\osdwspr.c

cl /nologo /O2 /D_USE_MATH_DEFINES /D_CRT_SECURE_NO_WARNINGS /I src\compat %SRC% /Fo:build\ /Fe:build\wsprd.exe /link /STACK:16777216
if errorlevel 1 ( echo BUILD FAILED & exit /b 1 )
echo BUILD OK
