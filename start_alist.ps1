$target = Get-ChildItem -Path "F:\Soft" -Recurse -Directory -Filter "aimp_terabox" | Where-Object { $_.FullName -like "*\Plugins\*"} | Select-Object -First 1
if ($null -eq $target) { 
    Write-Error "Could not find aimp_terabox directory"
    exit 1
}
$pluginDir = $target.FullName
$alistExe = Join-Path $pluginDir "alist.exe"
$dataPath = Join-Path $pluginDir "data"

Write-Host "Starting AList from $pluginDir"
# Kill if already running
Get-Process alist -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 1

# Start AList server
Start-Process -FilePath $alistExe -ArgumentList "server", "--data", "`"$dataPath`"" -WindowStyle Hidden

Write-Host "Waiting for AList to listen on 5244..."
for ($i = 0; $i -lt 15; $i++) {
    $port = Get-NetTCPConnection -LocalPort 5244 -State Listening -ErrorAction SilentlyContinue
    if ($port) {
        Write-Host "AList is active on port 5244!"
        break
    }
    Write-Host "Waiting... ($($i+1)/15)"
    Start-Sleep -Seconds 2
}

if (-not (Get-NetTCPConnection -LocalPort 5244 -State Listening -ErrorAction SilentlyContinue)) {
    Write-Error "AList failed to start or bind to port 5244."
}
