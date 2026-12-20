@echo off
cd /d "%~dp0"
build\MaverickHunterX.exe --preview > build\preview.log 2>&1
if errorlevel 1 (
    echo Preview stopped. See build\preview.log.
    pause
)
