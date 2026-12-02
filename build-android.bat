@echo off
rem Build Android Debug APK via Gradle wrapper.
setlocal
cd /d "%~dp0"
call Android\gradlew.bat -p Android assembleDebug || exit /b 1
