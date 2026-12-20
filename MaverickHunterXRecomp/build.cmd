@echo off
setlocal
cd /d "%~dp0"
set "W=V:\PoweredRock-backups\decomm-2026-12-06\workspace"
set "P=%W%\local\static-recomp-pilot"
set "E=%~dp0..\maverick-hunter-x-study\local\disc\PSP_GAME\SYSDIR\BOOT.BIN"
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
if not exist build mkdir build
cd build
if not exist generated mkdir generated
if not exist toolkit xcopy "%P%\psprecomp-c" toolkit\ /E /I /Q >nul
set "T=toolkit\tools\allegrexrecomp"
rem Keep the complete image for table reads. Only .text and import stubs are executable.
"C:\Users\user\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe" ..\prepare.py "%E%" || exit /b 1
cl /nologo /MT /O2 /std:c11 /Itoolkit\include /I%T% main.c %T%\decode.c %T%\container.c %T%\analyze.c %T%\emit.c %T%\keys.c %T%\crypto\*.c "%P%\build-c\Release\psprecomp.lib" /Fe:emit.exe || exit /b 1
emit.exe emit relative.elf generated mhx || exit /b 1
"C:\Users\user\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe" ..\index_disc.py  || exit /b 1
"C:\Users\user\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe" ..\units.py  || exit /b 1
cl /nologo /MT /Od /MP6 /bigobj /std:c11 /Itoolkit\include /Igenerated /c @sources.rsp || exit /b 1
call ..\link.cmd
