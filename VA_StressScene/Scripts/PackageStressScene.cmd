@echo off
rem Copyright (c) 2026 Vanan Andreas.
rem
rem Runs PackageStressScene.ps1 in Windows PowerShell, which every Windows 10 and 11 has, with the same arguments, for example:
rem   PackageStressScene.cmd -Configuration Shipping
powershell.exe -NoProfile -NoLogo -NonInteractive -ExecutionPolicy Bypass -File "%~dp0PackageStressScene.ps1" %*
exit /b %ERRORLEVEL%
