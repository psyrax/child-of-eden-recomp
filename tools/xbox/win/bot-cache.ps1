# Fill a D3D12 shader/pipeline cache for the console without anyone playing: the UWP build on the Windows PC,
# forced to the console's render target path (rtv), plays each archive with the bot cheats and a
# scripted pad, and stores shaders and pipelines in LocalState\eden\cache-rtv of the Windows package.
# Copy the result to C:\eden-xbox\seed with -Collect. One run per archive; runs one after another.
#
# Menu path (measured 2026-12-07 on console screenshots, with the user's save): A presses at 12-32 s
# reach Lumi's hub, X at 40 s opens Archive Select (on Matrix), one D-pad right per archive (Matrix 0,
# Evolution 1, Beauty 2, Passion 3, Journey 4, Hope 5), then A starts it.
param(
  [int[]]$Archives = @(0, 1, 2, 3, 4, 5),
  [int]$Seconds = 900,
  [switch]$Collect,
  [string]$Family = 'EdenXbox.Recomp_yefxdz9z4cqmc'
)
$ErrorActionPreference = 'Stop'
$names = 'matrix', 'evolution', 'beauty', 'passion', 'journey', 'hope'
$cache = Join-Path $env:LOCALAPPDATA "Packages\$Family\LocalState\eden\cache-rtv"

function PadScript([int]$archive, [int]$seconds) {
  $s = New-Object System.Collections.Generic.List[string]
  foreach ($t in 12000, 16000, 20000, 26000, 32000) { $s.Add("${t}:a:300") }
  $s.Add('40000:x:300')  # X in Lumi's hub opens Archive Select (A there plays the default archive)
  # Archive Select starts on Matrix; one D-pad right per archive (seen on console screenshots).
  $t = 41000
  for ($k = 0; $k -lt $archive; $k++) { $t += 3000; $s.Add("${t}:right:250") }
  $t += 2500; $s.Add("${t}:a:300")
  $t += 6000; $s.Add("${t}:a:300")  # second confirm, as in the phase 1 script
  # Bot: hold A (lock-on) or X every 5th step for 600 ms, release, 100 ms gap; B every 20 steps.
  $t += 6000; $i = 0
  while ($t -lt ($seconds - 5) * 1000) {
    $button = if ($i % 5 -eq 4) { 'x' } else { 'a' }
    $s.Add("${t}:${button}:600"); $t += 700; $i++
    if ($i % 20 -eq 0) { $s.Add("${t}:b:200"); $t += 300 }
  }
  return ($s -join ',')
}

if (-not $Collect) {
  foreach ($a in $Archives) {
    $pad = PadScript $a $Seconds
    "archive $a ($($names[$a])): pad script $($pad.Length) chars"
    if ($pad.Length -gt 32000) { throw 'pad script too long for an environment variable; lower -Seconds' }
    & powershell -NoProfile -ExecutionPolicy Bypass -File C:\eden-xbox\tools\uwp-measure.ps1 -Name "bot-cache-$a" `
      -Seconds $Seconds -SkipWarnings -Pad $pad `
      -ExtraToml "[gpu.d3d12]|render_target_path = 'rtv'|[app]|cache_root = '{app.root}/cache-rtv'" `
      -ExtraEnv 'EDEN_INVINCIBLE=1;EDEN_AUTOAIM=1;EDEN_DAMAGE=20' | Select-Object -Last 1
    $stages = Select-String -Path "C:\eden-xbox\logs\bot-cache-$a\stderr.txt" -Pattern "stage '" | ForEach-Object { ($_.Line -split "'")[1] }
    "  stages: $($stages -join ' > ')"
    Get-ChildItem "$cache\shaders\shareable" -File -ErrorAction SilentlyContinue | ForEach-Object { "  $($_.Name) $($_.Length) B" }
  }
}
New-Item -ItemType Directory -Force C:\eden-xbox\seed | Out-Null
Get-ChildItem "$cache\shaders\shareable" -File | Copy-Item -Destination C:\eden-xbox\seed -Force
Get-ChildItem C:\eden-xbox\seed -File | ForEach-Object { "seed: $($_.Name) $($_.Length) B" }
