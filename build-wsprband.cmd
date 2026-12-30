@echo off
REM Build the multi-station noisy test-band generator with MSVC.
REM Output: build\wsprband.exe
setlocal
call "%~dp0paths.cmd"
call "%VCVARS%" x64 >nul
if errorlevel 1 ( echo vcvars failed & exit /b 1 )

cd /d "%~dp0"
if not exist build mkdir build

set W=third_party\wsprd
set SRC=tests\wsprband.c %W%\wsprsim_utils.c %W%\wsprd_utils.c %W%\fano.c %W%\nhash.c %W%\tab.c

cl /nologo /O2 /D_USE_MATH_DEFINES /D_CRT_SECURE_NO_WARNINGS /I %W% /I src\compat %SRC% /Fo:build\ /Fe:build\wsprband.exe /link /STACK:16777216
if errorlevel 1 ( echo BUILD FAILED & exit /b 1 )
echo BUILD OK
