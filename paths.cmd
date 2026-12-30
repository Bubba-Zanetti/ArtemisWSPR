@echo off
REM Where the build finds its tools. Don't edit this for one computer: put the same
REM "set" lines in local-paths.cmd, which git ignores.
if exist "%~dp0local-paths.cmd" call "%~dp0local-paths.cmd"
if not defined VCVARS set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat
if not defined ARTEMIS set ARTEMIS=%~dp0..\ArtemisSDR-NXT
if not defined QTDIR set QTDIR=C:\Qt\6.8.3\msvc2022_64
if not defined NINJA set NINJA=ninja
