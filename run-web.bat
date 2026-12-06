@echo off
rem Serve and open a WebAssembly sample game in the default browser (builds first if missing).
rem   run-web.bat [topview|sideview|survivor] [port]   defaults: topview, 8000
setlocal
cd /d "%~dp0"

set "GAME=topview"
if /i "%~1"=="topview" (
    shift
) else if /i "%~1"=="sideview" (
    set "GAME=sideview"
    shift
) else if /i "%~1"=="survivor" (
    set "GAME=survivor"
    shift
)
set "PAGE=loom_%GAME%.html"
if not exist build-web\%PAGE% (
    call "%~dp0build-web.bat" || exit /b 1
)

set "PORT=%~1"
if not defined PORT set "PORT=8000"

set "PY=python"
where python >nul 2>nul
if errorlevel 1 set "PY=py -3"

echo Serving http://localhost:%PORT%/%PAGE% (Ctrl+C to stop)
start "" "http://localhost:%PORT%/%PAGE%"
%PY% -m http.server %PORT% -d build-web
