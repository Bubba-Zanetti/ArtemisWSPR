@echo off
REM Build the ArtemisWSPR live-RX engine. It links aethercore from the
REM Artemis-NXT tree, so Artemis is configured as the TOP-LEVEL project (its
REM CMake assumes that) and src/engine is injected into that build.
REM
REM Usage:
REM   build-engine.cmd configure   - CMake configure only
REM   build-engine.cmd build       - build the artemis-wspr target
REM   build-engine.cmd             - decoder + configure + build
setlocal
cd /d "%~dp0"

call "%~dp0paths.cmd"
if not exist "%ARTEMIS%\CMakeLists.txt" ( echo ArtemisSDR-NXT not found at %ARTEMIS%: see docs\BUILDING.md & exit /b 1 )
REM Keep this computer's folder names out of the program. A folder name with a space
REM has to be quoted, or the compiler reads the part after the space as a file.
set "TRIMDIR=%ARTEMIS%"
if "%TRIMDIR: =%"=="%TRIMDIR%" goto :trim_plain
set CL=/d1trimfile:"%ARTEMIS%\\" %CL%
goto :trim_done
:trim_plain
set CL=/d1trimfile:%ARTEMIS%\ %CL%
:trim_done
set ARTEMIS=%ARTEMIS:\=/%
set HERE=%~dp0
set BUILD=build-engine

set CMAKE=cmake
where %CMAKE% >nul 2>nul || set CMAKE="C:\Program Files\CMake\bin\cmake.exe"

call "%VCVARS%" x64 >nul
if errorlevel 1 ( echo vcvars failed & exit /b 1 )

set ACTION=%1
if "%ACTION%"=="" set ACTION=all

REM --- no-op hidapi stub so aethercore links without the GitHub-fetched lib ---
set HIDLIB=%ARTEMIS%/third_party/hidapi/lib/hidapi.lib
if not exist "%ARTEMIS%\third_party\hidapi\lib\hidapi.lib" (
    echo === hidapi stub ===
    if not exist "%ARTEMIS%\third_party\hidapi\lib" mkdir "%ARTEMIS%\third_party\hidapi\lib"
    cl /nologo /c /O2 /I "%ARTEMIS%\third_party\hidapi\include" ^
        "%HERE%compat-stubs\hidapi_stub.c" /Fo"%HERE%compat-stubs\hidapi_stub.obj"
    if errorlevel 1 ( echo HIDAPI STUB COMPILE FAILED & exit /b 1 )
    lib /nologo /out:"%ARTEMIS%\third_party\hidapi\lib\hidapi.lib" "%HERE%compat-stubs\hidapi_stub.obj"
    if errorlevel 1 ( echo HIDAPI STUB LIB FAILED & exit /b 1 )
)

REM --- the vendored decoder (plain C), so wsprd.exe lands beside the engine ---
if /I not "%ACTION%"=="build" (
    echo === decoder (wsprd.exe) ===
    call "%HERE%build-decoder.cmd" || ( echo DECODER BUILD FAILED & exit /b 1 )
)

if /I "%ACTION%"=="build" goto :build

echo === configure (Artemis top-level + injected engine) ===
%CMAKE% -S "%ARTEMIS%" -B %BUILD% -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_MAKE_PROGRAM="%NINJA%" ^
  -DCMAKE_PREFIX_PATH="%QTDIR%" ^
  -DARTEMISWSPR_ENGINE_DIR="%HERE:\=/%src/engine" ^
  -DARTEMISWSPR_WSPRD_EXE="%HERE:\=/%build/wsprd.exe" ^
  -DENABLE_ASR=OFF -DENABLE_VST=OFF -DENABLE_RADE=OFF -DENABLE_DSTAR=OFF ^
  -DENABLE_DFNR=OFF -DENABLE_SPECBLEACH=OFF -DENABLE_NVIDIA_AFX=OFF ^
  -DENABLE_MQTT=OFF -DAETHER_GPU_SPECTRUM=OFF ^
  -DCMAKE_DISABLE_FIND_PACKAGE_Qt6Keychain=ON
if errorlevel 1 ( echo CONFIGURE FAILED & exit /b 1 )
if /I "%ACTION%"=="configure" ( echo CONFIGURE OK & exit /b 0 )

:build
echo === build artemis-wspr + gui + self-tests ===
%CMAKE% --build %BUILD% --config Release --target artemis-wspr artemis-wspr-gui wspr-pipe-selftest wspr-tx-selftest wspr-txsession-selftest wspr-sched-selftest wspr-upload-selftest wspr-query-selftest wspr-level-selftest wspr-hl2-selftest wspr-anan-selftest wspr-band-selftest
if errorlevel 1 ( echo BUILD FAILED & exit /b 1 )

REM --- ensure Qt runtime is deployed beside the GUI exe (fallback if the
REM     windeployqt post-build step was skipped) ---
set GUIEXE=%BUILD%\artemiswspr-engine\artemis-wspr-gui.exe
if exist "%GUIEXE%" (
    if not exist "%BUILD%\artemiswspr-engine\Qt6Widgets.dll" (
        echo === windeployqt ===
        "%QTDIR%\bin\windeployqt.exe" --no-translations --no-compiler-runtime "%GUIEXE%"
    )
)
echo BUILD OK
