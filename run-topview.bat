@echo off
rem Run the PC top-down sample game (builds it first if missing).
setlocal
cd /d "%~dp0"
if not exist build\Debug\loom_topview.exe (
    call build.bat topview || exit /b 1
)
build\Debug\loom_topview.exe %*
