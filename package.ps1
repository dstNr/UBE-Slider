# Builds dist\UBE-Slider-<version>.7z from an already built tree (run build.bat first, with the
# Papyrus variables set so the .pex files exist). Packs only if the binary privacy gate prints CLEAN.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(UBESlider VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$seven = (Get-Command 7z -ErrorAction SilentlyContinue).Source
if (-not $seven) { $seven = 'C:\Program Files\7-Zip\7z.exe' }
if (-not (Test-Path $seven)) { throw '7z not found' }

$stage = 'build\stage'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
$plugins = "$stage\SKSE\Plugins"
$races = "$stage\meshes\actors\character\facegenmorphs\UBESlider.esp"
New-Item -ItemType Directory -Force $plugins, $races, "$stage\Scripts\Source" | Out-Null

function Put($src, $dst) {
  if (-not (Test-Path $src)) { throw "missing: $src" }
  Copy-Item $src $dst
}
Put build\UBESlider.dll $plugins
New-Item -ItemType Directory -Force "$stage\tools" | Out-Null
Put build\ubeconv-cli.exe "$stage\tools"
Put build\UBESliderPrebuild.exe "$stage\tools"
Put data\SKSE\Plugins\UBESlider.ini $plugins
Put build\UBESlider.esp $stage
# The compiler writes the Windows user name and machine name into the .pex header; scrub them.
foreach ($n in 'UBESlider', 'UBESlider_RaceMenu') {
  if (-not (Test-Path "build\scripts\$n.pex")) { throw "missing: build\scripts\$n.pex" }
  python tools\scrub_pex.py "build\scripts\$n.pex" "$stage\Scripts\$n.pex"
  if ($LASTEXITCODE -ne 0) { throw "scrub failed: $n" }
}
Get-ChildItem papyrus\*.psc | ForEach-Object { Copy-Item $_ "$stage\Scripts\Source" }
Put data\meshes\actors\character\facegenmorphs\UBESlider.esp\races.ini $races
Put LICENSE $stage
Put README.md $stage

$bash = (Get-Command bash -ErrorAction SilentlyContinue).Source
if (-not $bash) { $bash = 'C:\Program Files\Git\bin\bash.exe' }
$result = (& $bash tools/privacy-check-dist.sh build/stage) | Select-Object -Last 1
if ($result -ne 'CLEAN') { throw "privacy gate: $result" }

New-Item -ItemType Directory -Force dist | Out-Null
$out = "dist\UBE-Slider-$version.7z"
if (Test-Path $out) { Remove-Item $out }
& $seven a $out ".\$stage\*" | Out-Null
if ($LASTEXITCODE -ne 0) { throw '7z failed' }
Write-Output "PACKAGED $out"
