# Start, stop or check eden on the console through the Device Portal, and fetch its logs.
#   xbox-app.ps1 start [-Wait 60]   launch (retries while the console says the app is not ready)
#   xbox-app.ps1 stop               terminate it
#   xbox-app.ps1 status             running or not, commit and GPU memory
#   xbox-app.ps1 logs [-Out dir]    copy stderr.txt and the newest eden_*.log (stop it first: running logs are locked)
#   xbox-app.ps1 shot -Out file.png screenshot of the console
param(
  [Parameter(Mandatory)][ValidateSet('start', 'stop', 'status', 'logs', 'shot')][string]$Action,
  [string]$Console = $env:EDEN_XBOX_CONSOLE,
  [string]$Family = 'EdenXbox.Recomp_yefxdz9z4cqmc',
  [string]$Out = 'C:\eden-xbox\logs\xbox',
  [int]$Wait = 0
)
$ErrorActionPreference = 'Stop'
if (-not $Console) { throw "set -Console <console IP> or the EDEN_XBOX_CONSOLE environment variable (shown in Dev Home on the console)" }
$b = "https://${Console}:11443"
$jar = 'C:\eden-xbox\out\portal.cookies'
curl.exe -sk -m 15 -c $jar "$b/api/os/info" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "console $Console does not answer: is it in Dev Home with Device Portal on?" }
$t = (Get-Content $jar | Where-Object { $_ -match "`tCSRF-Token`t" } | ForEach-Object { ($_ -split "`t")[-1] }) | Select-Object -First 1
$H = @('-b', $jar, '-H', "X-CSRF-Token: $t")
$packages = (curl.exe -sk -m 20 "$b/api/app/packagemanager/packages" | ConvertFrom-Json).InstalledPackages
$pkg = $packages | Where-Object { $_.PackageFullName -like "$($Family.Split('_')[0])_*_$($Family.Split('_')[1])" } |
  Sort-Object { [version]($_.PackageFullName -split '_')[1] } | Select-Object -Last 1
if (-not $pkg) { throw "$Family is not installed on the console; run tools\xbox-deploy.ps1" }
$pf = $pkg.PackageFullName
$q = "knownfolderid=LocalAppData&packagefullname=$pf"
function Process { (curl.exe -sk "$b/api/resourcemanager/processes" | ConvertFrom-Json).Processes | Where-Object ImageName -like 'eden*' }
switch ($Action) {
  'start' {
    $app = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes("$Family!App"))
    $pk = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pf))
    for ($i = 0; $i -lt 10; $i++) {
      $c = curl.exe -sk @H -X POST -H 'Content-Length: 0' -o NUL -w '%{http_code}' "$b/api/taskmanager/app?appid=$app&package=$pk"
      if ($c -eq '200') { "started $pf"; break }
      "launch refused ($c), retrying"; Start-Sleep 15
    }
    if ($c -ne '200') { throw 'the console did not launch the app; look at Dev Home for an error' }
    if ($Wait) { Start-Sleep $Wait; if (Process) { "running after $Wait s" } else { "NOT running after $Wait s" } }
  }
  'stop' {
    $pk = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($pf))
    $c = curl.exe -sk @H -X DELETE -o NUL -w '%{http_code}' "$b/api/taskmanager/app?package=$pk"
    "stop: HTTP $c"
  }
  'status' {
    $p = Process
    $g = (curl.exe -sk "$b/api/resourcemanager/systemperf" | ConvertFrom-Json).GPUData.AvailableAdapters[0]
    if ($p) { "running ${pf}: commit $([int]($p.TotalCommit / 1MB)) MB, GPU dedicated $([int]($g.DedicatedMemoryUsed / 1MB))/$([int]($g.DedicatedMemory / 1MB)) MB" }
    else { "not running ($pf)" }
  }
  'logs' {
    New-Item -ItemType Directory -Force $Out | Out-Null
    curl.exe -sk "$b/api/filesystem/apps/file?$q&filename=stderr.txt&path=\LocalState" -o "$Out\stderr.txt"
    $l = curl.exe -sk "$b/api/filesystem/apps/files?$q&path=\LocalState\eden\logs" | ConvertFrom-Json
    $n = ($l.Items | Sort-Object DateCreated | Select-Object -Last 1).Name
    if ($n) { curl.exe -sk "$b/api/filesystem/apps/file?$q&filename=$n&path=\LocalState\eden\logs" -o "$Out\$n"; "log: $Out\$n" }
  }
  'shot' {
    New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
    curl.exe -sk @H -o $Out -w "shot HTTP %{http_code}, %{size_download} B`n" "$b/ext/screenshot?download=true"
  }
}
