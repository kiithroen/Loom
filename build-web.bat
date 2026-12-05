@echo off
rem Configure (first time) and build WebAssembly target via Emscripten.
setlocal
cd /d "%~dp0"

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

if not exist build-web\CMakeCache.txt (
    if defined NINJA_ARG (
        call emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release "%NINJA_ARG%" || exit /b 1
    ) else (
        call emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
    )
)
cmake --build build-web || exit /b 1
