@echo off
rem Run the PC survivor sample game (builds it first if missing).
setlocal
cd /d "%~dp0"
if not exist build\Debug\loom_survivor.exe (
    call build.bat survivor || exit /b 1
)
build\Debug\loom_survivor.exe %*
