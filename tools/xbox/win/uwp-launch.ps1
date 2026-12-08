# Runs in the interactive session (through run-interactive.ps1): activates the registered UWP app.
param([string]$Family = 'EdenXbox.Recomp_yefxdz9z4cqmc')
Start-Process "shell:AppsFolder\$Family!App"
"activation requested for $Family"
