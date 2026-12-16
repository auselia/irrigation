# Starts the Auselia bridge and restarts it if it ever exits. Run at startup by the scheduled
# task "Auselia bridge" (as SYSTEM). Output: C:\auselia\bridge.log
$ErrorActionPreference = "Continue"
foreach ($line in Get-Content C:\auselia\bridge.env) {
  if ($line -match '^\s*([A-Z_]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
}
Set-Location C:\auselia\irrigation\server\bridge
while ($true) {
  & C:\auselia\venv\Scripts\python.exe -m auselia_bridge *>> C:\auselia\bridge.log
  "$(Get-Date -Format s) bridge exited with $LASTEXITCODE, restarting in 10 s" | Out-File -Append C:\auselia\bridge.log
  Start-Sleep 10
}
