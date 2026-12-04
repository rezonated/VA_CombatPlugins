@echo off
rem Copyright (c) 2026 Vanan Andreas.
rem
rem Runs RunComboTests.ps1 in Windows PowerShell, which every Windows 10 and 11 has, with the same arguments, for example:
rem   RunComboTests.cmd -Suite Net -GAS Off
powershell.exe -NoProfile -NoLogo -NonInteractive -ExecutionPolicy Bypass -File "%~dp0RunComboTests.ps1" %*
exit /b %ERRORLEVEL%
