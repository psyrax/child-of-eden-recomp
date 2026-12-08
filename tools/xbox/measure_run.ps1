# Measures one run of eden.exe on the Windows PC: process memory (commit, working set, virtual size),
# GPU memory of the process (Windows "GPU Process Memory" counters) and threads, sampled every
# -Interval seconds into a CSV, plus the game log. Only touches C:\eden-xbox.
#
# Usage (from ssh, PowerShell):
#   powershell -ExecutionPolicy Bypass -File C:\eden-xbox\tools\measure_run.ps1 -Name d3d12-s1 `
#     [-Driver d3d12] [-Seconds 120] [-Scale 1] [-Pad "<ms>:<button>:<ms>,..."] [-Interval 2]
# Output: C:\eden-xbox\logs\<Name>\ (eden.log, samples.csv, summary.txt).
param([Parameter(Mandatory)][string]$Name, [string]$Driver = 'd3d12', [int]$Seconds = 120, [int]$Scale = 1,
      [string]$Pad = '', [int]$Interval = 2, [string]$BuildDir = 'C:\eden-xbox\ref-build',
      [string]$GameRoot = 'C:\eden\game', [string]$CacheRoot = 'C:\eden-xbox\cache', [switch]$SkipWarnings)
$ErrorActionPreference = 'Stop'

# Guards: never run on top of someone else's game, and never with a config that writes outside C:\eden-xbox.
if (Get-Process eden -ErrorAction SilentlyContinue) { throw 'eden.exe is already running (someone else may be using the GPU); wait until it exits.' }
$toml = Join-Path $BuildDir 'eden.toml'
# app.root is where saves, logs and settings are written; reading game data from C:\eden\game is fine.
if ((Test-Path $toml) -and (Select-String -Path $toml -Pattern "^\s*root\s*=\s*'C:/eden/" -Quiet)) {
  throw "$toml has app.root inside C:\eden (the desktop build's folder); point it at the build folder in C:\eden-xbox."
}
if (-not $BuildDir.StartsWith('C:\eden-xbox')) { throw 'BuildDir must be inside C:\eden-xbox.' }

$out = "C:\eden-xbox\logs\$Name"
New-Item -ItemType Directory -Force $out, $CacheRoot | Out-Null

$gargs = @("--title.game_root=$GameRoot", "--gpu.driver=$Driver", "--app.cache_root=$CacheRoot",
  '--gpu.xenos.allow_invalid_fetch_constants=true', '--gpu.xenos.readback_memexport=true',
  '--gpu.xenos.readback_memexport_lazy=true', '--gpu.xenos.clear_memory_page_state=false',
  "--gpu.resolution_scale_x=$Scale", "--gpu.resolution_scale_y=$Scale", '--hid.sdl.gyro_test=true',
  '--ui.fullscreen=false', '--ui.window_width=1280', '--ui.window_height=720')

$psi = New-Object System.Diagnostics.ProcessStartInfo (Join-Path $BuildDir 'eden.exe')
$psi.Arguments = $gargs -join ' '
$psi.WorkingDirectory = $BuildDir; $psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true; $psi.RedirectStandardError = $true
$psi.EnvironmentVariables.Remove('NoDefaultCurrentDirectoryInExePath')
$psi.EnvironmentVariables['SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS'] = '1'
$psi.EnvironmentVariables['EDEN_PAD_SCRIPT'] = $Pad
if ($SkipWarnings) { $psi.EnvironmentVariables['EDEN_SKIP_WARNINGS'] = '1' }

$log = [System.IO.StreamWriter]::new("$out\eden.log", $false); $log.AutoFlush = $true
$p = New-Object System.Diagnostics.Process; $p.StartInfo = $psi
$handler = { if ($EventArgs.Data -ne $null) { $Event.MessageData.WriteLine($EventArgs.Data) } }
$e1 = Register-ObjectEvent $p OutputDataReceived -Action $handler -MessageData $log
$e2 = Register-ObjectEvent $p ErrorDataReceived -Action $handler -MessageData $log
$t0 = Get-Date
$p.Start() | Out-Null; $p.BeginOutputReadLine(); $p.BeginErrorReadLine()
"started pid=$($p.Id) driver=$Driver scale=$Scale seconds=$Seconds pad='$Pad' args=$($psi.Arguments)" | Out-File "$out\summary.txt" -Encoding utf8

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
      foreach ($s in $c.CounterSamples) {
        if ($s.Path -match 'dedicated usage') { $ded += $s.CookedValue } else { $sh += $s.CookedValue }
      }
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
  if (-not $exited) { $p.Kill(); $p.WaitForExit(10000) | Out-Null }
  Start-Sleep -Milliseconds 500
  Unregister-Event -SourceIdentifier $e1.Name; Unregister-Event -SourceIdentifier $e2.Name; $log.Close()
  $code = if ($exited) { $p.ExitCode } else { 'killed at time limit' }
  $lines = @("exit: $code after $([int]((Get-Date) - $t0).TotalSeconds) s",
    "peak private (commit) MB: $($peak.private)", "peak working set MB: $($peak.ws)", "peak virtual GB: $($peak.virt)",
    "peak GPU dedicated MB: $($peak.ded)", "peak GPU shared MB: $($peak.sh)")
  $lines | Out-File "$out\summary.txt" -Append -Encoding utf8
  $lines
}
