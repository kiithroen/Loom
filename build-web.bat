@echo off
rem Configure (first time) and build WebAssembly targets via Emscripten.
rem   build-web.bat          release build in build-web\ (what package-web.bat ships)
rem   build-web.bat --dev    optimized dev build in build-web-dev\ (RelWithDebInfo: LOOM_DEV on, -O3, function names for the browser profiler)
setlocal
cd /d "%~dp0"

set "BUILD_DIR=build-web"
set "BUILD_TYPE=Release"
if /i "%~1"=="--dev" (
    set "BUILD_DIR=build-web-dev"
    set "BUILD_TYPE=RelWithDebInfo"
) else if not "%~1"=="" (
    echo build-web.bat: unknown argument "%~1" ^(expected --dev^)
    exit /b 2
)

if not defined EMSDK (
    if exist "C:\emsdk\emsdk_env.bat" (
        set "EMSDK=C:\emsdk"
    ) else if exist "D:\emsdk\emsdk_env.bat" (
        set "EMSDK=D:\emsdk"
    ) else (
        echo EMSDK environment variable is not set and emsdk_env.bat was not found in C:\emsdk or D:\emsdk. 1>&2
        exit /b 1
    )
)

call "%EMSDK%\emsdk_env.bat" >nul 2>nul || exit /b 1

where cmake >nul 2>nul
if errorlevel 1 (
    if exist "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "PATH=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
    )
)

set "NINJA_ARG="
where ninja >nul 2>nul
if errorlevel 1 (
    if exist "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" (
        set "NINJA_ARG=-DCMAKE_MAKE_PROGRAM=C:/Program Files/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    ) else if exist "%LOCALAPPDATA%\Android\Sdk\cmake\3.22.1\bin\ninja.exe" (
        set "NINJA_ARG=-DCMAKE_MAKE_PROGRAM=%LOCALAPPDATA%\Android\Sdk\cmake\3.22.1\bin\ninja.exe"
    )
)

rem Emscripten's RelWithDebInfo default (-O2 -g) keeps DWARF, which limits post-link wasm optimizations. The dev build
rem optimizes like the release build and keeps only function names so timings stay close to the shipped build.
if not exist %BUILD_DIR%\CMakeCache.txt (
    if defined NINJA_ARG (
        call emcmake cmake -S . -B %BUILD_DIR% -G Ninja -DCMAKE_BUILD_TYPE=%BUILD_TYPE% "%NINJA_ARG%" ^
            "-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O3 -DNDEBUG" "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O3 -DNDEBUG" ^
            "-DCMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO=--profiling-funcs" || exit /b 1
    ) else (
        call emcmake cmake -S . -B %BUILD_DIR% -G Ninja -DCMAKE_BUILD_TYPE=%BUILD_TYPE% ^
            "-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O3 -DNDEBUG" "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O3 -DNDEBUG" ^
            "-DCMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO=--profiling-funcs" || exit /b 1
    )
)
cmake --build %BUILD_DIR% || exit /b 1
