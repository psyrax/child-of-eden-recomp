# Measures one run of the UWP eden package on the Windows PC, like measure_run.ps1 does for the desktop
# build: launches it in the desktop session, samples commit, working set, virtual size and GPU memory
# of eden.exe every -Interval seconds, stops it after -Seconds and copies the game log.
# Settings go to LocalState\eden\eden.toml and environment to LocalState\env.txt (read by the UWP
# entry point) because a launched UWP app takes no command line or environment.
param([Parameter(Mandatory)][string]$Name, [int]$Seconds = 150, [int]$Scale = 1, [string]$Pad = '',
      [int]$Interval = 2, [switch]$SkipWarnings, [string]$Family = 'EdenXbox.Recomp_yefxdz9z4cqmc',
      [string]$GameRoot = 'C:/eden-xbox/layout/game', [string]$Audio = '', [string]$LogLevel = '',
      [string]$ExtraToml = '', [string]$ExtraEnv = '')
$ErrorActionPreference = 'Stop'
if (Get-Process eden -ErrorAction SilentlyContinue) { throw 'eden.exe is already running (someone else may be using the GPU); wait until it exits.' }
$local = Join-Path $env:LOCALAPPDATA "Packages\$Family\LocalState"
if (-not (Test-Path $local)) { throw "$local missing: register the package first (uwp-package.ps1 through run-interactive.ps1)" }
$state = Join-Path $local 'eden'
$out = "C:\eden-xbox\logs\$Name"
New-Item -ItemType Directory -Force $out, $state | Out-Null
@"
[title]
game_root = '$GameRoot'

[gpu]
driver = 'd3d12'
resolution_scale_x = $Scale
resolution_scale_y = $Scale

[gpu.xenos]
allow_invalid_fetch_constants = true
readback_memexport = true
readback_memexport_lazy = true
clear_memory_page_state = false

[ui]
fullscreen = false
window_width = 1280
window_height = 720
"@ | Set-Content -Encoding ascii (Join-Path $state 'eden.toml')
if ($LogLevel) { "`n[log]`nlevel = '$LogLevel'`nflush_level = '$LogLevel'" | Add-Content -Encoding ascii (Join-Path $state 'eden.toml') }
if ($Audio) { "`n[apu]`ndriver = '$Audio'" | Add-Content -Encoding ascii (Join-Path $state 'eden.toml') }
# Extra TOML, lines separated by '|', e.g. "[gpu.d3d12]|render_target_path = 'rtv'".
if ($ExtraToml) { "`n" + ($ExtraToml -replace '\|', "`n") | Add-Content -Encoding ascii (Join-Path $state 'eden.toml') }
$envLines = @("EDEN_PAD_SCRIPT=$Pad")
if ($SkipWarnings) { $envLines += 'EDEN_SKIP_WARNINGS=1' }
# KEY=VALUE pairs separated by ';', e.g. 'EDEN_INVINCIBLE=1;EDEN_AUTOAIM=1'
if ($ExtraEnv) { $envLines += $ExtraEnv -split ';' }
$envLines | Set-Content -Encoding ascii (Join-Path $local 'env.txt')
if (Test-Path "$state\logs") { Remove-Item "$state\logs\*" -Force -ErrorAction SilentlyContinue }

& powershell -NoProfile -ExecutionPolicy Bypass -File C:\eden-xbox\tools\run-interactive.ps1 `
  -Script C:\eden-xbox\tools\uwp-launch.ps1 -Log "$out\launch.log" -TimeoutSeconds 30 | Out-Null
$t0 = Get-Date
$p = $null
while (-not $p -and ((Get-Date) - $t0).TotalSeconds -lt 30) { Start-Sleep -Milliseconds 500; $p = Get-Process eden -ErrorAction SilentlyContinue | Select -First 1 }
if (-not $p) { "eden.exe did not start within 30 s" | Tee-Object "$out\summary.txt"; exit 1 }
"started pid=$($p.Id) scale=$Scale seconds=$Seconds pad='$Pad' path=$($p.Path)" | Out-File "$out\summary.txt" -Encoding utf8
$csv = "$out\samples.csv"
't_s,private_mb,working_set_mb,virtual_gb,threads,gpu_dedicated_mb,gpu_shared_mb' | Out-File $csv -Encoding ascii
$peak = @{ private = 0; ws = 0; virt = 0; ded = 0; sh = 0 }
try {
  while (-not $p.HasExited -and ((Get-Date) - $t0).TotalSeconds -lt $Seconds) {
    Start-Sleep -Seconds $Interval
    if ($p.HasExited) { break }
    $p.Refresh()
    $ded = 0; $sh = 0
    try {
      $c = Get-Counter -Counter "\GPU Process Memory(pid_$($p.Id)*)\Dedicated Usage", "\GPU Process Memory(pid_$($p.Id)*)\Shared Usage" -ErrorAction Stop
      foreach ($s in $c.CounterSamples) { if ($s.Path -match 'dedicated usage') { $ded += $s.CookedValue } else { $sh += $s.CookedValue } }
    } catch { }
    $row = [ordered]@{ t = [int]((Get-Date) - $t0).TotalSeconds; pr = [math]::Round($p.PrivateMemorySize64 / 1MB);
      ws = [math]::Round($p.WorkingSet64 / 1MB); vg = [math]::Round($p.VirtualMemorySize64 / 1GB, 2); th = $p.Threads.Count;
      de = [math]::Round($ded / 1MB); sh = [math]::Round($sh / 1MB) }
    ($row.Values -join ',') | Out-File $csv -Append -Encoding ascii
    if ($row.pr -gt $peak.private) { $peak.private = $row.pr }; if ($row.ws -gt $peak.ws) { $peak.ws = $row.ws }
    if ($row.vg -gt $peak.virt) { $peak.virt = $row.vg }; if ($row.de -gt $peak.ded) { $peak.ded = $row.de }
    if ($row.sh -gt $peak.sh) { $peak.sh = $row.sh }
  }
} finally {
  $exited = $p.HasExited
  if (-not $exited) { Stop-Process -Id $p.Id -Force; Start-Sleep -Seconds 2 }
  $code = if ($exited) { $p.ExitCode } else { 'killed at time limit' }
  @("exit: $code after $([int]((Get-Date) - $t0).TotalSeconds) s", "peak private (commit) MB: $($peak.private)",
    "peak working set MB: $($peak.ws)", "peak virtual GB: $($peak.virt)", "peak GPU dedicated MB: $($peak.ded)",
    "peak GPU shared MB: $($peak.sh)") | Out-File "$out\summary.txt" -Append -Encoding utf8
  Get-ChildItem "$state\logs" -File -ErrorAction SilentlyContinue | Copy-Item -Destination $out -Force
  if (Test-Path "$local\stdout.txt") { Copy-Item "$local\stdout.txt" "$out\stdout.txt" -Force }
  if (Test-Path "$local\stderr.txt") { Copy-Item "$local\stderr.txt" "$out\stderr.txt" -Force }
  Get-Content "$out\summary.txt"
}
