@echo off
rem Serve and open WebAssembly sample game in the default browser (builds first if missing).
setlocal
cd /d "%~dp0"
if not exist build-web\loom_topview.html (
    call "%~dp0build-web.bat" || exit /b 1
)

set "PORT=%~1"
if not defined PORT set "PORT=8000"

set "PY=python"
where python >nul 2>nul
if errorlevel 1 set "PY=py -3"

echo Serving http://localhost:%PORT%/loom_topview.html (Ctrl+C to stop)
start "" "http://localhost:%PORT%/loom_topview.html"
%PY% -m http.server %PORT% -d build-web
