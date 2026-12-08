# Upload the console settings (package\xbox-eden.toml, as C:\eden-xbox\out\eden.toml), env.txt and the
# user's save (from the Windows package's LocalState on the Windows PC) to the installed app's LocalState on
# the console, through the Device Portal. Idempotent: folders that exist are left as they are.
param(
  [string]$Console = $env:EDEN_XBOX_CONSOLE,
  [string]$Family = 'EdenXbox.Recomp_yefxdz9z4cqmc',
  [string]$Toml = 'C:\eden-xbox\out\eden.toml',
  [string]$User = "$env:LOCALAPPDATA\Packages\EdenXbox.Recomp_yefxdz9z4cqmc\LocalState\eden\user",
  # Shader and pipeline storage of all six levels, made by tools\bot-cache.ps1 on the console's render
  # path (rtv). Each file is uploaded when the console has none or a smaller one.
  [string]$SeedDir = 'C:\eden-xbox\seed'
)
$ErrorActionPreference = 'Stop'
if (-not $Console) { throw "set -Console <console IP> or the EDEN_XBOX_CONSOLE environment variable (shown in Dev Home on the console)" }
$b = "https://${Console}:11443"
$jar = 'C:\eden-xbox\out\portal.cookies'
foreach ($f in $Toml, $User) { if (-not (Test-Path $f)) { throw "$f missing" } }
curl.exe -sk -m 15 -c $jar "$b/api/os/info" | Out-Null
if ($LASTEXITCODE -ne 0) { throw "console $Console does not answer: is it in Dev Home with Device Portal on?" }
$t = (Get-Content $jar | Where-Object { $_ -match "`tCSRF-Token`t" } | ForEach-Object { ($_ -split "`t")[-1] }) | Select-Object -First 1
$H = @('-b', $jar, '-H', "X-CSRF-Token: $t")
# The full name changes with the package version: resolve it from the installed packages.
$packages = (curl.exe -sk -m 20 "$b/api/app/packagemanager/packages" | ConvertFrom-Json).InstalledPackages
$PackageFullName = ($packages | Where-Object { $_.PackageFullName -like "$($Family.Split('_')[0])_*_$($Family.Split('_')[1])" } |
  Sort-Object { [version]($_.PackageFullName -split '_')[1] } | Select-Object -Last 1).PackageFullName
if (-not $PackageFullName) { throw "$Family is not installed on the console; run tools\xbox-deploy.ps1" }
$q = "knownfolderid=LocalAppData&packagefullname=$PackageFullName"
$failed = 0
function Upload([string]$file, [string]$dir) {
  $c = curl.exe -sk @H -o NUL -w '%{http_code}' -F "$(Split-Path $file -Leaf)=@$file" "$b/api/filesystem/apps/file?$q&path=$dir"
  "upload $dir\$(Split-Path $file -Leaf): $c"
  if ($c -ne '200') { $script:failed++ }
}
function MakeDir([string]$parent, [string]$name) {
  curl.exe -sk @H -X POST -H 'Content-Length: 0' -o NUL "$b/api/filesystem/apps/folder?$q&path=$parent&newfoldername=$name" | Out-Null
}
MakeDir '\LocalState' 'eden'
Upload $Toml '\LocalState\eden'
$envFile = 'C:\eden-xbox\out\env.txt'
'EDEN_SKIP_WARNINGS=1' | Set-Content -Encoding ascii $envFile
Upload $envFile '\LocalState'
Get-ChildItem $User -Recurse -Directory | Sort-Object { $_.FullName.Length } | ForEach-Object {
  $rel = $_.FullName.Substring($User.Length)
  MakeDir ('\LocalState\eden\user' + (Split-Path $rel)).TrimEnd('\') $_.Name
}
MakeDir '\LocalState\eden' 'user'
Get-ChildItem $User -Recurse -Directory | Sort-Object { $_.FullName.Length } | ForEach-Object {
  $rel = $_.FullName.Substring($User.Length)
  MakeDir ('\LocalState\eden\user' + (Split-Path $rel)).TrimEnd('\') $_.Name
}
Get-ChildItem $User -Recurse -File | ForEach-Object {
  Upload $_.FullName ('\LocalState\eden\user' + $_.DirectoryName.Substring($User.Length))
}
$shareable = '\LocalState\eden\cache\shaders\shareable'
$seeds = Get-ChildItem $SeedDir -File -Filter '5553084C.*' -ErrorAction SilentlyContinue
if ($seeds) {
  MakeDir '\LocalState\eden' 'cache'
  MakeDir '\LocalState\eden\cache' 'shaders'
  MakeDir '\LocalState\eden\cache\shaders' 'shareable'
  $list = curl.exe -sk "$b/api/filesystem/apps/files?$q&path=$shareable" | ConvertFrom-Json
  foreach ($seed in $seeds) {
    $have = $list.Items | Where-Object { $_.Name -eq $seed.Name }
    if ($have -and $have.FileSize -ge $seed.Length) { "$($seed.Name): console has $($have.FileSize) B >= seed $($seed.Length) B, kept" }
    else { Upload $seed.FullName $shareable }
  }
}
if ($failed) { throw "$failed uploads failed" }
'config and save uploaded'
