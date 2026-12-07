@echo off
rem Run the PC LoomZero game (builds it first if missing).
setlocal
cd /d "%~dp0"
if not exist build\Debug\loom_loomzero.exe (
    call build.bat loomzero || exit /b 1
)
build\Debug\loom_loomzero.exe %*
