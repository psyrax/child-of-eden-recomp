# Lay out the UWP package in C:\eden-xbox\layout and register it (loose files, Windows Developer
# Mode, no signing). Game data goes into layout\game (copied on the Windows PC only, never elsewhere).
# Idempotent: re-running refreshes binaries and the manifest and re-registers.
param(
  [string]$Build = 'C:\eden-xbox\build-uwp',
  [string]$Layout = 'C:\eden-xbox\layout',
  [string]$Source = 'C:\eden-xbox\package',
  [string]$GameData = 'C:\eden\game',
  [switch]$NoRegister
)
$ErrorActionPreference = 'Stop'
$exe = Get-ChildItem $Build -Filter eden.exe -Recurse | Select -First 1
if (-not $exe) { throw "eden.exe not found under $Build; build it first (tools\uwp-project.cmd)" }
if (-not (Test-Path "$GameData\default.xex")) { throw "$GameData\default.xex missing" }
New-Item -ItemType Directory -Force $Layout | Out-Null
# Binaries next to eden.exe (the modules are staged there by the SDK).
Get-ChildItem $exe.DirectoryName -File | Where-Object { $_.Extension -in '.exe','.dll' } | Copy-Item -Destination $Layout -Force
Copy-Item "$Source\AppxManifest.xml" $Layout -Force
Copy-Item "$Source\Assets" $Layout -Recurse -Force
if (-not (Test-Path "$Layout\game\default.xex")) {
  robocopy $GameData "$Layout\game" /E /NFL /NDL /NJH /NJS | Out-Null
}
"layout: $((Get-ChildItem $Layout -File).Count) files, game files: $((Get-ChildItem "$Layout\game" -Recurse -File).Count)"
if ($NoRegister) { exit 0 }
$old = Get-AppxPackage EdenXbox.Recomp
if ($old) { Remove-AppxPackage $old.PackageFullName }
Add-AppxPackage -Register "$Layout\AppxManifest.xml"
$pkg = Get-AppxPackage EdenXbox.Recomp
if (-not $pkg) { throw 'registration did not produce a package' }
"registered: $($pkg.PackageFullName)"
# Settings live in LocalState\eden (app.root of a packaged app); point game: at the package copy.
$state = Join-Path $env:LOCALAPPDATA "Packages\$($pkg.PackageFamilyName)\LocalState\eden"
New-Item -ItemType Directory -Force $state | Out-Null
$toml = Join-Path $state 'eden.toml'
if (-not (Test-Path $toml)) {
  "[title]`ngame_root = '$(($Layout + '\game') -replace '\\','/')'`n" | Set-Content -Encoding ascii $toml
}
"settings: $toml"
"family: $($pkg.PackageFamilyName)"
