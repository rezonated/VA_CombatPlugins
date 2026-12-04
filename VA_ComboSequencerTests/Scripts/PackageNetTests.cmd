@echo off
rem Copyright (c) 2026 Vanan Andreas.
rem
rem Runs PackageNetTests.ps1 in Windows PowerShell, which every Windows 10 and 11 has, with the same arguments, for example:
rem   PackageNetTests.cmd -GAS On -Configuration Shipping
powershell.exe -NoProfile -NoLogo -NonInteractive -ExecutionPolicy Bypass -File "%~dp0PackageNetTests.ps1" %*
exit /b %ERRORLEVEL%
