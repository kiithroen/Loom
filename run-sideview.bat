@echo off
rem Run the PC side-scrolling sample game (builds it first if missing).
setlocal
cd /d "%~dp0"
if not exist build\Debug\loom_sideview.exe (
    call build.bat sideview || exit /b 1
)
build\Debug\loom_sideview.exe %*
