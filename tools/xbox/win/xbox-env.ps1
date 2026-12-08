# Writes env.txt (KEY=VALUE lines from -Env, separated by ';') to the console app's LocalState.
param([Parameter(Mandatory)][string]$Env, [string]$Console = $env:EDEN_XBOX_CONSOLE)
$ErrorActionPreference = 'Stop'
if (-not $Console) { throw "set -Console <console IP> or the EDEN_XBOX_CONSOLE environment variable (shown in Dev Home on the console)" }
$b = "https://${Console}:11443"; $jar = 'C:\eden-xbox\out\portal.cookies'
curl.exe -sk -m 15 -c $jar "$b/api/os/info" | Out-Null
$t = (Get-Content $jar | Where-Object { $_ -match "`tCSRF-Token`t" } | ForEach-Object { ($_ -split "`t")[-1] }) | Select-Object -First 1
$pf = ((curl.exe -sk "$b/api/app/packagemanager/packages" | ConvertFrom-Json).InstalledPackages | Where-Object PackageFullName -like 'EdenXbox.Recomp_*' | Sort-Object { [version]($_.PackageFullName -split '_')[1] } | Select-Object -Last 1).PackageFullName
$f = 'C:\eden-xbox\out\env.txt'
$Env -split ';' | Set-Content -Encoding ascii $f
Get-Content $f
curl.exe -sk -b $jar -H "X-CSRF-Token: $t" -o NUL -w "env.txt upload %{http_code}`n" -F "env.txt=@$f" "$b/api/filesystem/apps/file?knownfolderid=LocalAppData&packagefullname=$pf&path=\LocalState"
