@echo off
rem SteamLinkTwoPass: double-click to remove the two-pass driver from SteamVR (close SteamVR first).
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0uninstall.ps1" %*
pause
