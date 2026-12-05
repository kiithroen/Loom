@echo off
rem Survivor enemy-tier benchmark: Release build of loom_survivor_bench, then run it.
rem Usage: bench.bat [enemy counts...]   (default 100 300 1000)
setlocal
cd /d "%~dp0"
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

if not exist build\CMakeCache.txt (
    "%CMAKE%" -S . -B build -G "Visual Studio 18 2026" -A x64 || exit /b 1
)
"%CMAKE%" --build build --config Release --target loom_survivor_bench || exit /b 1
build\Release\loom_survivor_bench.exe %*
