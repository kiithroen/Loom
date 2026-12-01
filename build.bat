@echo off
rem 구성(처음 한 번) → Debug 빌드 → 골든 테스트. 인자로 --update 를 주면 테스트 기대 파일을 지금 출력으로 다시 쓴다
setlocal
cd /d "%~dp0"
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

if not exist build\CMakeCache.txt (
    "%CMAKE%" -S . -B build -G "Visual Studio 18 2026" -A x64 || exit /b 1
)
"%CMAKE%" --build build --config Debug || exit /b 1
build\Debug\loom_tests.exe %*
