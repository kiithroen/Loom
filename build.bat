@echo off
rem Configure (first time) -> Debug build -> golden tests. Pass --update to overwrite expected files.
setlocal
cd /d "%~dp0"
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

if not exist build\CMakeCache.txt (
    "%CMAKE%" -S . -B build -G "Visual Studio 18 2026" -A x64 || exit /b 1
)
"%CMAKE%" --build build --config Debug || exit /b 1
build\Debug\loom_game.exe --dump-host Game\TopView\host_manifest.json || exit /b 1
build\Debug\loom_sideview.exe --dump-host Game\SideView\host_manifest.json || exit /b 1
build\Debug\loom_tests.exe %*
