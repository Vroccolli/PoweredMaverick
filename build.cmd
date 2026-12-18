@echo off
cd /d "%~dp0"
"%SystemRoot%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /optimize+ /out:PoweredMaverick.exe /resource:native\inputs.txt,inputs.txt /resource:native\disc-index.tsv,disc-index.tsv Launcher.cs PoweredDisc.cs
if errorlevel 1 (
  pause
  exit /b 1
)
