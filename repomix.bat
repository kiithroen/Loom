@echo off
call npx repomix -c repomix.core.json
if errorlevel 1 exit /b %errorlevel%
call npx repomix -c repomix.game.json
