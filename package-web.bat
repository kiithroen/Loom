@echo off
rem Build the WebAssembly target and gather the upload bundle: dist\web (index.html at the root) and dist\loom-web.zip.
setlocal
cd /d "%~dp0"

call "%~dp0build-web.bat" || exit /b 1

set "OUT=dist\web"
set "ZIP=dist\loom-web.zip"
if exist "%OUT%" rmdir /s /q "%OUT%"
mkdir "%OUT%" || exit /b 1

copy /y "build-web\loom_topview.html" "%OUT%\index.html" >nul || exit /b 1
for %%F in (loom_topview.js loom_topview.wasm loom_topview.data) do (
    copy /y "build-web\%%F" "%OUT%\%%F" >nul || exit /b 1
)

if exist "%ZIP%" del /q "%ZIP%"
powershell -NoProfile -Command "Compress-Archive -Path '%OUT%\*' -DestinationPath '%ZIP%'" || exit /b 1

echo Web bundle: %OUT%\ and %ZIP%
