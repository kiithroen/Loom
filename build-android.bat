@echo off
rem Build the Android app via the Gradle wrapper. Each game is a product flavor (topview, sideview, survivor).
rem   build-android.bat [game]            debug APK (all games when game is omitted)
rem   build-android.bat [game] --profile  optimized dev APK (native RelWithDebInfo with LOOM_DEV on, debug-signed)
rem   build-android.bat [game] --release  signed release AAB (store upload) and APK (device test); needs signing info, see Docs\build.md
setlocal
cd /d "%~dp0"
set "FLAVOR="
if /i "%~1"=="topview" set "FLAVOR=Topview"
if /i "%~1"=="sideview" set "FLAVOR=Sideview"
if /i "%~1"=="survivor" set "FLAVOR=Survivor"
if defined FLAVOR shift
if "%~1"=="" (
    call Android\gradlew.bat -p Android assemble%FLAVOR%Debug || exit /b 1
    exit /b 0
)
if /i "%~1"=="--profile" (
    call Android\gradlew.bat -p Android assemble%FLAVOR%Profile || exit /b 1
    exit /b 0
)
if /i "%~1"=="--release" (
    call Android\gradlew.bat -p Android bundle%FLAVOR%Release assemble%FLAVOR%Release || exit /b 1
    exit /b 0
)
echo build-android.bat: unknown argument "%~1" (expected [topview^|sideview^|survivor] [--profile^|--release])
exit /b 2
