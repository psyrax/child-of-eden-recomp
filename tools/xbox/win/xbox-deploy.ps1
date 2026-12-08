# Install out\EdenXbox.msix on the console through the Device Portal REST API (Dev Mode).
# Assumes Device Portal without authentication (if yours has a user and password, add `-u user:pass` to the
# curl calls). Every POST still needs the
# CSRF token that the portal sets as a cookie on the first GET. Uses curl.exe: Windows PowerShell 5.1
# fails the portal's TLS handshake. Polls the install state until it finishes.
param(
  [string]$Console = $env:EDEN_XBOX_CONSOLE,
  [string]$Out = 'C:\eden-xbox\out',
  [string]$VCLibs = 'C:\Program Files (x86)\Microsoft SDKs\Windows Kits\10\ExtensionSDKs\Microsoft.VCLibs\14.0\Appx\Retail\x64\Microsoft.VCLibs.x64.14.00.appx',
  [int]$TimeoutMinutes = 30
)
$ErrorActionPreference = 'Stop'
if (-not $Console) { throw "set -Console <console IP> or the EDEN_XBOX_CONSOLE environment variable (shown in Dev Home on the console)" }
$base = "https://${Console}:11443"
$jar = Join-Path $Out 'portal.cookies'
foreach ($f in "$Out\EdenXbox.msix", "$Out\EdenXboxLocal.cer", $VCLibs) {
  if (-not (Test-Path $f)) { throw "$f missing; run tools\xbox-msix.ps1 first" }
}
if (Test-Path $jar) { Remove-Item $jar }
$info = curl.exe -sk -m 15 -c $jar "$base/api/os/info"
if ($LASTEXITCODE -ne 0) { throw "console $Console does not answer on 11443: is it in Dev Home with Device Portal on?" }
"console: $info"
$token = (Get-Content $jar | Where-Object { $_ -match "`tCSRF-Token`t" } | ForEach-Object { ($_ -split "`t")[-1] }) | Select-Object -First 1
$headers = @()
if ($token) { $headers = @('-H', "X-CSRF-Token: $token") } else { 'no CSRF cookie set; posting without it' }

$start = Get-Date
$code = curl.exe -sk -b $jar @headers -o "$Out\deploy-response.txt" -w '%{http_code}' `
  -F "EdenXbox.msix=@$Out\EdenXbox.msix" -F "Microsoft.VCLibs.x64.14.00.appx=@$VCLibs" `
  -F "EdenXboxLocal.cer=@$Out\EdenXboxLocal.cer" `
  "$base/api/app/packagemanager/package?package=EdenXbox.msix"
"upload: HTTP $code in $([int]((Get-Date) - $start).TotalSeconds) s; $(Get-Content "$Out\deploy-response.txt" -Raw)"
if ($code -notmatch '^20') { throw "upload refused (HTTP $code)" }

$deadline = (Get-Date).AddMinutes($TimeoutMinutes)
while ((Get-Date) -lt $deadline) {
  Start-Sleep -Seconds 10
  $state = curl.exe -sk -b $jar -o "$Out\deploy-state.txt" -w '%{http_code}' "$base/api/app/packagemanager/state"
  if ($state -eq '204') { continue }  # still installing
  "install state: HTTP $state $(Get-Content "$Out\deploy-state.txt" -Raw)"
  "total: $([int]((Get-Date) - $start).TotalSeconds) s"
  exit ([int]($state -ne '200'))
}
throw "install did not finish in $TimeoutMinutes min; check Dev Home"
