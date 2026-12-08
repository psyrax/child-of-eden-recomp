# Build a signed MSIX of the layout for the console (Xbox Dev Mode sideload). Personal use only: the
# package carries game data and never leaves the user's machines (the Windows PC and the console).
# Signing uses a self-signed code-signing certificate, CN=EdenXboxLocal (the manifest publisher), kept
# in Cert:\CurrentUser\My; its public part is exported to out\EdenXboxLocal.cer for the deploy.
# Idempotent: reuses the certificate, rebuilds the package.
param(
  [string]$Layout = 'C:\eden-xbox\layout',
  [string]$Out = 'C:\eden-xbox\out',
  [string]$Kit = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64',
  [switch]$Compress
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path "$Layout\AppxManifest.xml")) { throw "no layout in $Layout; run tools\uwp-package.ps1 -NoRegister first" }
if (-not (Test-Path "$Layout\game\default.xex")) { throw "layout has no game data; run tools\uwp-package.ps1 -NoRegister first" }
New-Item -ItemType Directory -Force $Out | Out-Null

$subject = 'CN=EdenXboxLocal'
$cert = Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $subject -and $_.NotAfter -gt (Get-Date) } |
  Sort-Object NotAfter -Descending | Select-Object -First 1
if (-not $cert) {
  $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject -CertStoreLocation Cert:\CurrentUser\My `
    -KeyUsage DigitalSignature -FriendlyName 'EdenXbox local sideload' -NotAfter (Get-Date).AddYears(2) `
    -TextExtension @('2.5.29.19={text}')
  "created certificate $($cert.Thumbprint)"
}
Export-Certificate -Cert $cert -FilePath "$Out\EdenXboxLocal.cer" -Type CERT | Out-Null

$msix = Join-Path $Out 'EdenXbox.msix'
if (Test-Path $msix) { Remove-Item $msix }
$pack = @('pack', '/d', $Layout, '/p', $msix, '/o')
if (-not $Compress) { $pack += '/nc' }  # game data barely compresses; packing without it is much faster
& "$Kit\makeappx.exe" @pack | Select-Object -Last 2
if ($LASTEXITCODE -ne 0) { throw "makeappx failed ($LASTEXITCODE)" }
& "$Kit\signtool.exe" sign /fd SHA256 /sha1 $cert.Thumbprint /s My $msix | Select-Object -Last 1
if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE)" }
"msix: $msix ($([math]::Round((Get-Item $msix).Length / 1MB)) MB)"
"cert: $Out\EdenXboxLocal.cer ($($cert.Thumbprint))"
