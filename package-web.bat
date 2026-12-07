@echo off
rem Build the WebAssembly targets and gather one game's upload bundle (index.html at the root) and its zip.
rem   package-web.bat [topview|sideview|loomzero|survivor]   topview (default): dist\web, dist\loom-web.zip / others: dist\web-<game>, dist\loom-<game>-web.zip
setlocal
cd /d "%~dp0"

set "GAME=%~1"
if not defined GAME set "GAME=topview"
if /i "%GAME%"=="topview" (
    set "GAME=topview"
    set "OUT=dist\web"
    set "ZIP=dist\loom-web.zip"
) else if /i "%GAME%"=="sideview" (
    set "GAME=sideview"
    set "OUT=dist\web-sideview"
    set "ZIP=dist\loom-sideview-web.zip"
) else if /i "%GAME%"=="loomzero" (
    set "GAME=loomzero"
    set "OUT=dist\web-loomzero"
    set "ZIP=dist\loom-loomzero-web.zip"
) else if /i "%GAME%"=="survivor" (
    set "GAME=survivor"
    set "OUT=dist\web-survivor"
    set "ZIP=dist\loom-survivor-web.zip"
) else (
    echo package-web.bat: unknown game "%GAME%" ^(expected topview, sideview, loomzero or survivor^)
    exit /b 2
)
set "TARGET=loom_%GAME%"

call "%~dp0build-web.bat" || exit /b 1

if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%" || exit /b 1

copy /y "build-web\%TARGET%.html" "%OUT%\index.html" >nul || exit /b 1
for %%F in (%TARGET%.js %TARGET%.wasm %TARGET%.data) do (
    copy /y "build-web\%%F" "%OUT%\%%F" >nul || exit /b 1
)
copy /y "Licenses\THIRD_PARTY_LICENSES.txt" "%OUT%\THIRD_PARTY_LICENSES.txt" >nul || exit /b 1

if exist "%ZIP%" del /q "%ZIP%"
powershell -NoProfile -Command "Compress-Archive -Path '%OUT%\*' -DestinationPath '%ZIP%'" || exit /b 1

echo Web bundle: %OUT%\ and %ZIP%
