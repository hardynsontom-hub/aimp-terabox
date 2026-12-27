@echo off
echo Starting AIMP TeraBox Plugin Compilation...
cd /d "%~dp0"
powershell -ExecutionPolicy Bypass -File "%~dp0build.ps1"
echo.
echo ----------------------------------------------------
echo Compilation process finished.
pause
