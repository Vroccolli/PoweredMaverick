@echo off
cd /d "%~dp0"
if not exist PoweredMaverick.exe call build.cmd
if not exist PoweredMaverick.exe exit /b 1
start "" "%~dp0PoweredMaverick.exe"
