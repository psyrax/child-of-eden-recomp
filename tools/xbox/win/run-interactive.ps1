# Run a PowerShell script inside the interactive desktop session of the current user (needed for
# package registration and for launching a UWP app; an SSH session cannot do either). A temporary
# scheduled task runs it hidden; the task is deleted afterwards. Output goes to -Log.
param(
  [Parameter(Mandatory)][string]$Script,
  [Parameter(Mandatory)][string]$Log,
  [string]$Arguments = '',
  [int]$TimeoutSeconds = 300
)
$ErrorActionPreference = 'Stop'
$name = 'eden-xbox-interactive'
if (Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue) {
  Unregister-ScheduledTask -TaskName $name -Confirm:$false
}
if (Test-Path $Log) { Remove-Item $Log -Force }
$cmd = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -Command `"& '$Script' $Arguments *> '$Log'`""
$action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument $cmd
$principal = New-ScheduledTaskPrincipal -UserId ([Security.Principal.WindowsIdentity]::GetCurrent().Name) -LogonType Interactive -RunLevel Limited
Register-ScheduledTask -TaskName $name -Action $action -Principal $principal | Out-Null
try {
  Start-ScheduledTask -TaskName $name
  $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
  Start-Sleep -Seconds 2
  while ((Get-ScheduledTask -TaskName $name).State -eq 'Running') {
    if ((Get-Date) -gt $deadline) { Stop-ScheduledTask -TaskName $name; "TIMEOUT after $TimeoutSeconds s"; break }
    Start-Sleep -Seconds 2
  }
  "task result: $((Get-ScheduledTaskInfo -TaskName $name).LastTaskResult)"
} finally {
  Unregister-ScheduledTask -TaskName $name -Confirm:$false
}
if (Test-Path $Log) { Get-Content $Log }
