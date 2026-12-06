@echo off
rem Build the Android app via the Gradle wrapper.
rem   build-android.bat            debug APK
rem   build-android.bat --release  signed release AAB (store upload) and APK (device test); needs signing info, see Docs\build.md
setlocal
cd /d "%~dp0"
if "%~1"=="" (
    call Android\gradlew.bat -p Android assembleDebug || exit /b 1
    exit /b 0
)
if /i "%~1"=="--release" (
    call Android\gradlew.bat -p Android bundleRelease assembleRelease || exit /b 1
    exit /b 0
)
echo build-android.bat: unknown argument "%~1" (expected none or --release)
exit /b 2
