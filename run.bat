@echo off
rem Run PC sample game (builds first if missing).
setlocal
cd /d "%~dp0"
if not exist build\Debug\loom_topview.exe (
    call build.bat || exit /b 1
)
build\Debug\loom_topview.exe %*
