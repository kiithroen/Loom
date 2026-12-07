@echo off
rem Build the WebAssembly targets (incremental), then serve one sample game with caching disabled and open it in the default browser.
rem   run-web.bat [topview|sideview|loomzero|survivor] [port]   defaults: topview, 8000
setlocal
cd /d "%~dp0"

set "GAME=topview"
if "%~1"=="" goto :game_done
if /i "%~1"=="topview" (
    shift
) else if /i "%~1"=="sideview" (
    set "GAME=sideview"
    shift
) else if /i "%~1"=="loomzero" (
    set "GAME=loomzero"
    shift
) else if /i "%~1"=="survivor" (
    set "GAME=survivor"
    shift
) else (
    for /f "delims=0123456789" %%A in ("%~1") do (
        echo run-web.bat: unknown game "%~1" ^(expected topview, sideview, loomzero or survivor^)
        exit /b 2
    )
)
:game_done
set "PAGE=loom_%GAME%.html"
call "%~dp0build-web.bat" || exit /b 1

set "PORT=%~1"
if not defined PORT set "PORT=8000"
for /f "delims=0123456789" %%A in ("%PORT%") do (
    echo run-web.bat: invalid port "%PORT%"
    exit /b 2
)

set "PY=python"
where python >nul 2>nul
if errorlevel 1 set "PY=py -3"

echo Serving http://localhost:%PORT%/%PAGE% (Ctrl+C to stop)
%PY% "%~dp0Tools\serve_web.py" %PORT% -d build-web --open "http://localhost:%PORT%/%PAGE%"
