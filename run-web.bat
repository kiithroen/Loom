@echo off
rem Build the WebAssembly targets (incremental), then serve one sample game with caching disabled and open it in the default browser.
rem   run-web.bat [topview|sideview|survivor] [port] [--dev]   defaults: topview, 8000, release build
rem   --dev serves the optimized dev build (build-web.bat --dev, build-web-dev\)
setlocal
cd /d "%~dp0"

set "GAME=topview"
set "PORT=8000"
set "DEV_ARG="
set "BUILD_DIR=build-web"
:parse
if "%~1"=="" goto :parsed
if /i "%~1"=="topview" (set "GAME=topview" & goto :next)
if /i "%~1"=="sideview" (set "GAME=sideview" & goto :next)
if /i "%~1"=="survivor" (set "GAME=survivor" & goto :next)
if /i "%~1"=="--dev" (set "DEV_ARG=--dev" & set "BUILD_DIR=build-web-dev" & goto :next)
rem Anything else must be a port: all digits
for /f "delims=0123456789" %%A in ("%~1") do goto :bad_arg
set "PORT=%~1"
:next
shift
goto :parse
:bad_arg
echo run-web.bat: unknown argument "%~1" ^(expected topview, sideview, survivor, a port or --dev^)
exit /b 2
:parsed
set "PAGE=loom_%GAME%.html"
call "%~dp0build-web.bat" %DEV_ARG% || exit /b 1

set "PY=python"
where python >nul 2>nul
if errorlevel 1 set "PY=py -3"

echo Serving http://localhost:%PORT%/%PAGE% from %BUILD_DIR% (Ctrl+C to stop)
%PY% "%~dp0Tools\serve_web.py" %PORT% -d %BUILD_DIR% --open "http://localhost:%PORT%/%PAGE%"
