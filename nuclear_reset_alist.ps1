$target = Get-ChildItem -Path "F:\Soft" -Recurse -Directory -Filter "aimp_terabox" | Where-Object { $_.FullName -like "*\Plugins\*"} | Select-Object -First 1
if ($null -eq $target) { 
    Write-Error "Could not find aimp_terabox directory"
    exit 1
}
$pluginDir = $target.FullName
$alistExe = Join-Path $pluginDir "alist.exe"
$dataPath = Join-Path $pluginDir "data"

Write-Host "Target: $pluginDir"

Write-Host "1. Stopping AIMP and AList..."
Get-Process AIMP -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process alist -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 3

Write-Host "2. Deleting AList data folder (Full Reset)..."
if (Test-Path $dataPath) {
    Remove-Item -Path $dataPath -Recurse -Force
}

Write-Host "3. Pre-creating AList database with password 'admin'..."
# This command creates the database and sets the admin password immediately
Start-Process -FilePath $alistExe -ArgumentList "admin", "set", "admin", "--data", "`"$dataPath`"" -Wait -NoNewWindow

Write-Host "4. Updating config.ini..."
$configPath = Join-Path $pluginDir "config.ini"
if (Test-Path $configPath) {
    $content = Get-Content $configPath
    # Clean up any AList section and re-add fresh
    $newContent = @()
    $inAlistSection = $false
    foreach ($line in $content) {
        if ($line -match "\[AList\]") { $inAlistSection = $true; continue }
        if ($inAlistSection -and $line -match "\[.*\]") { $inAlistSection = $false }
        if (-not $inAlistSection) { $newContent += $line }
    }
    $newContent += "`r`n[AList]`r`nUser=admin`r`nPass=admin`r`nPort=5244"
    Set-Content $configPath $newContent
}

Write-Host "Reset COMPLETE! Please start AIMP manually now."
