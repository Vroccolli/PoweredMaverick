@echo off
setlocal
cd /d "%~dp0"
echo Normal difficulty. Diagnostic stage selection. No save files.
choice /c 012345678 /m "0 Highway, 1 Penguin, 2 Chameleon, 3 Eagle, 4 Octopus, 5 Armadillo, 6 Kuwanger, 7 Mammoth, 8 Mandrill"
if errorlevel 10 exit /b 1
if not errorlevel 1 exit /b 1
set /a id=%errorlevel%-1
build\MaverickHunterX.exe --preview 0 "370-375=8,505-508=10,540-545=4000,625-630=4000" %id% > build\preview.log 2>&1
if errorlevel 1 (
    echo Preview stopped. See build\preview.log.
    pause
)
