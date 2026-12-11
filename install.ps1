<#
  SteamLinkTwoPass: install the two-pass driver for SteamVR (no administrator rights). See README.md.

  Copies build\driver\steamlink_twopass to %LOCALAPPDATA%\Programs\SteamLinkTwoPass\steamlink_twopass, registers
  that folder with SteamVR (vrpathreg adddriver) and writes %LOCALAPPDATA%\SteamLinkTwoPass\twopass.txt
  (two_pass=1) if it is not there yet. Run with SteamVR closed. Undo: Uninstall.cmd.

  Build first:  cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release
                cmake --build build

  Credits: this is the two-pass switch of RuBi by Minty245, https://github.com/Minty245/RuBi (MIT).
#>
$ErrorActionPreference = 'Stop'
$src = Join-Path $PSScriptRoot 'build\driver\steamlink_twopass'
$root = Join-Path $env:LOCALAPPDATA 'Programs\SteamLinkTwoPass'
$dest = Join-Path $root 'steamlink_twopass'
$data = Join-Path $env:LOCALAPPDATA 'SteamLinkTwoPass'
$setting = Join-Path $data 'twopass.txt'
$vrpaths = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
$version = (Get-Content (Join-Path $PSScriptRoot 'VERSION') -ErrorAction SilentlyContinue | Select-Object -First 1)

Write-Host ''
Write-Host "SteamLinkTwoPass $version" -ForegroundColor Cyan
Write-Host 'Turns on NVENC two-pass encoding for Steam Link''s stream to the Steam Frame. Nothing else.'
Write-Host ''
Write-Host 'Credits' -ForegroundColor Yellow
Write-Host '  This is the two-pass switch of RuBi by Minty245, taken out on its own:'
Write-Host '    https://github.com/Minty245/RuBi' -ForegroundColor Green
Write-Host '  RuBi is "full colour for Steam Link": it sends the Steam Frame colour at full resolution'
Write-Host '  (4:4:4 or 4:2:2 instead of the usual 4:2:0), so red text and fine coloured detail stay sharp.'
Write-Host '  It comes with a settings app, a part for the headset, and optional encoder settings.'
Write-Host '  Two-pass is one of those settings, and the only thing this driver takes from it.'
Write-Host '  Want the full colour or the other options? Use RuBi itself. All credit for the method goes there.'
Write-Host ''

if (-not (Test-Path (Join-Path $src 'bin\win64\driver_steamlink_twopass.dll'))) {
    throw "The driver is not built yet ($src). Build it first; the commands are in README.md."
}
foreach ($p in 'vrserver', 'vrmonitor', 'vrcompositor') {
    if (Get-Process $p -ErrorAction SilentlyContinue) { throw 'SteamVR is running. Close SteamVR, then run this again.' }
}
if (-not (Test-Path $vrpaths)) { throw "SteamVR's path file is missing ($vrpaths). Start SteamVR once, close it, and run this again." }
$paths = Get-Content -Raw $vrpaths | ConvertFrom-Json
$vrpathreg = $null
foreach ($r in @($paths.runtime)) {
    $c = Join-Path $r 'bin\win64\vrpathreg.exe'
    if (Test-Path $c) { $vrpathreg = $c; break }
}
if (-not $vrpathreg) { throw 'vrpathreg.exe was not found in the SteamVR folder.' }

# An earlier copy of this driver lived inside another project under another name: take it out, keep its setting.
$oldRoot = Join-Path $env:LOCALAPPDATA 'Programs\MRRacing\twopass'
$oldDest = Join-Path $oldRoot 'mrr_twopass'
if (Test-Path $oldDest) {
    Write-Host 'Replacing the earlier copy of this driver (mrr_twopass)...'
    & $vrpathreg removedriver $oldDest | Out-Null
    Remove-Item -Recurse -Force $oldRoot
    $oldSetting = Join-Path $env:LOCALAPPDATA 'MRRacing\twopass.txt'
    if ((Test-Path $oldSetting) -and -not (Test-Path $setting)) {
        New-Item -ItemType Directory -Force -Path $data | Out-Null
        Copy-Item $oldSetting $setting
    }
}

foreach ($d in @((Get-Content -Raw $vrpaths | ConvertFrom-Json).external_drivers)) {
    if ($d -match '\\(RuBi|SteamLinkFullColour|SteamLinkPyrowave)\\') {
        Write-Warning "Another Steam Link encoder hook is registered: $d. While it is loaded this driver stays out. Use one of them at a time."
    }
}

if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force -Path $root | Out-Null
Copy-Item -Recurse -Force $src $dest
Set-Content -Encoding ASCII -Path (Join-Path $root 'vrpathreg.path') -Value $vrpathreg
foreach ($f in 'CREDITS.md', 'LICENSE', 'README.md') {
    $p = Join-Path $PSScriptRoot $f
    if (Test-Path $p) { Copy-Item -Force $p $root }
}

& $vrpathreg adddriver $dest
if ($LASTEXITCODE -ne 0) { Write-Warning "vrpathreg adddriver returned $LASTEXITCODE" }
$listed = [bool](@((Get-Content -Raw $vrpaths | ConvertFrom-Json).external_drivers) | Where-Object { $_ -and $_.TrimEnd('\') -ieq $dest })
if (-not $listed) { throw "SteamVR's driver list ($vrpaths) does not contain $dest after vrpathreg." }

New-Item -ItemType Directory -Force -Path $data | Out-Null
if (-not (Test-Path $setting)) { Set-Content -Encoding ASCII -Path $setting -Value 'two_pass=1' }

Write-Host "Installed and registered: $dest" -ForegroundColor Green
Write-Host "Setting: $setting (two_pass=1 or two_pass=0, read when a stream starts)"
Write-Host "Log:     $data\logs\twopass.log"
Write-Host 'Start SteamVR and connect the Frame. The log then says: two-pass (quarter resolution) is on for this stream.'
if (Test-Path (Join-Path $env:TEMP 'steamlink_twopass_off')) { Write-Warning '%TEMP%\steamlink_twopass_off exists: the driver stays inactive until you delete it.' }
