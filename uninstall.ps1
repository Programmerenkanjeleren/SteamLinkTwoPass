<#
  SteamLinkTwoPass: remove the two-pass driver from SteamVR. Run with SteamVR closed. See README.md.
  Unregisters and deletes %LOCALAPPDATA%\Programs\SteamLinkTwoPass. The setting and the log in
  %LOCALAPPDATA%\SteamLinkTwoPass are kept.
#>
$ErrorActionPreference = 'Stop'
$root = Join-Path $env:LOCALAPPDATA 'Programs\SteamLinkTwoPass'
$dest = Join-Path $root 'steamlink_twopass'
foreach ($p in 'vrserver', 'vrmonitor', 'vrcompositor') {
    if (Get-Process $p -ErrorAction SilentlyContinue) { throw 'SteamVR is running. Close SteamVR, then run this again.' }
}
$vrpathreg = $null
$saved = Join-Path $root 'vrpathreg.path'
if (Test-Path $saved) { $vrpathreg = (Get-Content $saved | Select-Object -First 1).Trim() }
if ($vrpathreg -and (Test-Path $vrpathreg)) {
    & $vrpathreg removedriver $dest
    Write-Host "Unregistered $dest"
} else {
    Write-Warning "vrpathreg not found: remove $dest from %LOCALAPPDATA%\openvr\openvrpaths.vrpath (external_drivers) by hand."
}
if (Test-Path $root) { Remove-Item -Recurse -Force $root }
Write-Host 'Removed (the setting and the log in %LOCALAPPDATA%\SteamLinkTwoPass are kept).' -ForegroundColor Green
