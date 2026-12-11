@echo off
rem SteamLinkTwoPass: double-click to install the two-pass driver for SteamVR (close SteamVR first).
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
pause
