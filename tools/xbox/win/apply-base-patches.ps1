# Create branch `uwp` in C:\eden-xbox\rexglue-sdk with patches 0001-0016 as one baseline commit. Idempotent.
$ErrorActionPreference = 'Continue'
Set-Location C:\eden-xbox\rexglue-sdk
git config core.autocrlf false
$exists = git branch --list uwp
if ($exists) { "branch uwp already exists: $(git log --oneline -1 uwp)"; exit 0 }
$dirty = git status --porcelain --untracked-files=no
if ($dirty) { "ERROR: SDK tree has local changes; inspect with git status"; exit 1 }
git checkout -q -b uwp v0.11.0
$names = @()
foreach ($p in Get-ChildItem C:\eden-xbox\src\patches\sdk\*.patch | Sort-Object Name) {
  if ($p.Name -ge '0017') { continue }
  cmd /c "git apply --check --ignore-whitespace `"$($p.FullName)`" 2>&1"
  if ($LASTEXITCODE -ne 0) { "ERROR: $($p.Name) does not apply (rc=$LASTEXITCODE)"; exit 1 }
  cmd /c "git apply --ignore-whitespace `"$($p.FullName)`" 2>&1"
  "applied $($p.Name) rc=$LASTEXITCODE"; $names += $p.Name
}
git add -A
git -c user.name=eden -c user.email=eden@localhost commit -q -m "Baseline: eden patch series 0001-0016"
git log --oneline -2
