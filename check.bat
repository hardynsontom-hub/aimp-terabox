@echo off
echo Full path of this script: %~dp0
echo Current directory: %CD%
echo.
echo Searching for apiStorage.h in current folder...
dir apiStorage.h /s
echo.
echo Searching for MSBuild in current folder...
where msbuild
echo.
pause
