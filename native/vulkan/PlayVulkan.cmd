@echo off
setlocal
cd /d "%~dp0"
set "POWEREDUP_RENDER_SCALE=3"
python pc_vulkan.py
if errorlevel 1 pause
