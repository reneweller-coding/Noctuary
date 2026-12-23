# Noctuary -- the manual on its own, from a build that is already there, with the standalone
# MUTED while it photographs itself.
#
#   powershell -File Deploy\export_manual.ps1 [-Toolchain intel|msvc]
#
# build_release.ps1 calls it as part of a release (23.12.2026; it had a copy of its own, unmuted).
#
# The standalone writes its state into the player's settings when it closes, as after any session, so
# the picture's preset replaced what the player had left open (23.12.2026). The settings are copied
# aside first and put back at the end, whatever happens in between. Not while the instrument is open:
# it would write over them itself.
param(
    [ValidateSet("msvc", "intel")]
    [string]$Toolchain = "intel"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Set-Location $root
$python = "Tools\TextureGen\.venv\Scripts\python.exe"
$buildDir = Join-Path $root ($(if ($Toolchain -eq "intel") { "build\release" } else { "build\release-msvc" }))
$exe = Join-Path $buildDir "Plugin\Noctuary_artefacts\Release\Standalone\Noctuary.exe"
if (-not (Test-Path $exe)) { throw "no release standalone at $exe -- run build_release.ps1 -SkipManual -NoSetup first" }

$manualDir = Join-Path $root "docs\manual"
$manualWork = Join-Path $root "work\manual"
if (Test-Path $manualWork) { Remove-Item $manualWork -Recurse -Force }
New-Item -ItemType Directory -Force $manualWork | Out-Null
$env:AMBIENT_MUTE = "1"                    # the pictures are the same; the sound is not wanted
$env:AMBIENT_PRESET = "Tidal Expanse"      # four sources, the Cosmos, a delay and a strike in use
$env:AMBIENT_MANUAL = $manualWork
$clip = Get-ChildItem (Join-Path $root "Library\FieldRecordings") -Filter "*_loop.flac" -ErrorAction SilentlyContinue | Sort-Object Name | Select-Object -First 1
if ($clip) { $env:AMBIENT_MANUAL_CLIP = $clip.FullName }
$env:AMBIENT_PACKS = Join-Path $root "Library\Packs"
if (Get-Process Noctuary -ErrorAction SilentlyContinue) { throw "Noctuary is open: close it first, its settings would get mixed up with the export's" }
$settingsDir = Join-Path $env:APPDATA "Noctuary"
$kept = Join-Path $root "work\settings-before-manual"
New-Item -ItemType Directory -Force $kept | Out-Null
$names = @("Noctuary.settings", "Noctuary.frame")
foreach ($n in $names) {
    Remove-Item (Join-Path $kept $n) -Force -ErrorAction SilentlyContinue
    if (Test-Path (Join-Path $settingsDir $n)) { Copy-Item (Join-Path $settingsDir $n) (Join-Path $kept $n) }
}
try {
    $mp = Start-Process $exe -PassThru
    if (-not $mp.WaitForExit(120000)) { $mp.Kill(); $mp.WaitForExit(); throw "the manual export did not finish" }
} finally {
    foreach ($n in $names) {
        if (Test-Path (Join-Path $kept $n)) { Copy-Item (Join-Path $kept $n) (Join-Path $settingsDir $n) -Force }
        else { Remove-Item (Join-Path $settingsDir $n) -Force -ErrorAction SilentlyContinue }   # there was none
    }
    Remove-Item env:AMBIENT_MANUAL, env:AMBIENT_PRESET, env:AMBIENT_MANUAL_CLIP, env:AMBIENT_PACKS, env:AMBIENT_MUTE -ErrorAction SilentlyContinue
}
& $python (Join-Path $root "Tools\make_manual.py") --dir $manualWork
if ($LASTEXITCODE -ne 0) { throw "the manual did not print" }
New-Item -ItemType Directory -Force $manualDir | Out-Null
$copyFailed = $false
Get-ChildItem $manualWork -File | ForEach-Object {
    try { Copy-Item $_.FullName (Join-Path $manualDir $_.Name) -Force -ErrorAction Stop }
    catch { $copyFailed = $true }
}
if ($copyFailed) { Write-Warning "docs\manual could not be fully updated (a file is open there); the installer takes the manual from $manualWork" }
$pdf = Join-Path $manualWork "Noctuary-Manual.pdf"
if (Test-Path $pdf) { Write-Host ("  manual: {0:N1} MB" -f ((Get-Item $pdf).Length / 1MB)) -ForegroundColor Green } else { throw "no manual PDF was written" }
