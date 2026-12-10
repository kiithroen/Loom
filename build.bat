@echo off
rem Configure (first time) -> Debug build -> host manifests -> tests.
rem Usage: build.bat [common|topview|sideview|loomzero|survivor] [test words...] [--update]
rem   no scope  everything: all targets, every sample manifest, every test executable
rem   common    loom CLI, loom_tests_common (Loom language/VM, runtime, framework) and loom_tests_render (GPU drawing)
rem   topview   top-down sample, its capture tool, manifest and loom_tests_topview
rem   sideview  side-scroller sample, its capture tool, manifest and loom_tests_sideview
rem   loomzero  LoomZero game, its capture tool, manifests (game and capture scenes) and loom_tests_loomzero
rem   survivor  survivor sample, its capture and bench tools, manifest and loom_tests_survivor
rem   test words  run only the tests whose group name equals a word or whose name contains it (needs a scope)
rem              e.g. build.bat loomzero move shot
rem   --update  rewrite golden expected files (only the common tests have them)
setlocal EnableDelayedExpansion
cd /d "%~dp0"
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"

set "SCOPE=all"
set "UPDATE="
set "WORDS="
:args
if "%~1"=="" goto args_done
if /i "%~1"=="--update" (
    set "UPDATE=--update"
) else if /i "%~1"=="common" (
    set "SCOPE=common"
) else if /i "%~1"=="topview" (
    set "SCOPE=topview"
) else if /i "%~1"=="sideview" (
    set "SCOPE=sideview"
) else if /i "%~1"=="loomzero" (
    set "SCOPE=loomzero"
) else if /i "%~1"=="survivor" (
    set "SCOPE=survivor"
) else (
    set "WORDS=%WORDS% %~1"
)
shift
goto args
:args_done
if defined WORDS if "%SCOPE%"=="all" (
    echo test words need a scope: build.bat [common^|topview^|sideview^|loomzero^|survivor] [test words...]
    exit /b 2
)

if not exist build\CMakeCache.txt (
    "%CMAKE%" -S . -B build -G "Visual Studio 18 2026" -A x64 || exit /b 1
)

set "TARGETS="
set "TESTS=common render topview sideview loomzero survivor"
if "%SCOPE%"=="common" (
    set "TARGETS=--target loom_cli loom_tests_common loom_tests_render"
    set "TESTS=common render"
)
if "%SCOPE%"=="topview" (
    set "TARGETS=--target loom_topview loom_topview_capture loom_tests_topview"
    set "TESTS=topview"
)
if "%SCOPE%"=="sideview" (
    set "TARGETS=--target loom_sideview loom_sideview_capture loom_tests_sideview"
    set "TESTS=sideview"
)
if "%SCOPE%"=="loomzero" (
    set "TARGETS=--target loom_loomzero loom_loomzero_capture loom_tests_loomzero"
    set "TESTS=loomzero"
)
if "%SCOPE%"=="survivor" (
    set "TARGETS=--target loom_survivor loom_survivor_capture loom_survivor_bench loom_tests_survivor"
    set "TESTS=survivor"
)
rem --parallel builds independent projects together; /MP (CMakeLists.txt) splits each project's files across cores
"%CMAKE%" --build build --config Debug --parallel %TARGETS% || exit /b 1

if "%SCOPE%"=="all" set "DUMP_TOPVIEW=1"
if "%SCOPE%"=="topview" set "DUMP_TOPVIEW=1"
if "%SCOPE%"=="all" set "DUMP_SIDEVIEW=1"
if "%SCOPE%"=="sideview" set "DUMP_SIDEVIEW=1"
if "%SCOPE%"=="all" set "DUMP_LOOMZERO=1"
if "%SCOPE%"=="loomzero" set "DUMP_LOOMZERO=1"
if "%SCOPE%"=="all" set "DUMP_SURVIVOR=1"
if "%SCOPE%"=="survivor" set "DUMP_SURVIVOR=1"
if defined DUMP_TOPVIEW (
    build\Debug\loom_topview.exe --dump-host Game\TopView\host_manifest.json || exit /b 1
)
if defined DUMP_SIDEVIEW (
    build\Debug\loom_sideview.exe --dump-host Game\SideView\host_manifest.json || exit /b 1
)
if defined DUMP_LOOMZERO (
    build\Debug\loom_loomzero.exe --dump-host Game\LoomZero\host_manifest.json || exit /b 1
    rem Capture scene host manifest; loom_tests_loomzero compiles CaptureScenes against it
    build\Debug\loom_loomzero_capture.exe --dump-host Game\LoomZero\CaptureScenes\host_manifest.json || exit /b 1
)
if defined DUMP_SURVIVOR (
    build\Debug\loom_survivor.exe --dump-host Game\Survivor\host_manifest.json || exit /b 1
)

rem Run every selected test executable even if an earlier one fails, then report once
set "FAILED="
set "ONLY="
if defined WORDS set "ONLY= only:%WORDS%"
rem A test executable exits with 4 when none of its tests matched the words; that fails only if no executable matched.
rem Any other non-zero exit, crashes included, is a failure (delayed !errorlevel! is read after each run; no labels, the file is LF)
set "MATCHED="
for %%t in (%TESTS%) do (
    build\Debug\loom_tests_%%t.exe %UPDATE% %WORDS%
    if !errorlevel! neq 4 (
        if !errorlevel! neq 0 set "FAILED=1"
        set "MATCHED=1"
    )
)
if defined WORDS if not defined MATCHED (
    echo build.bat: no test matched:%WORDS%
    set "FAILED=1"
)
if defined FAILED (
    echo build.bat: tests FAILED [%TESTS%]%ONLY%
    exit /b 1
)
if defined UPDATE (
    echo build.bat: expected files rewritten, review them with git diff
    exit /b 0
)
echo build.bat: tests passed [%TESTS%]%ONLY%
