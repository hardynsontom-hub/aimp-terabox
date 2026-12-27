$targets = Get-ChildItem -Path "F:\Soft" -Recurse -Directory -Filter "aimp_terabox"
if ($null -eq $targets -or $targets.Count -eq 0) { 
    Write-Error "Could not find any aimp_terabox directory in F:\Soft"
    exit 1
}

Write-Host "Stopping AIMP and AList..."
Get-Process AIMP -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process alist -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 2

# Also clear the log file to ensure we see fresh results
$logPath = "C:\Users\may\AIMP_TeraBox.log"
# Clear log but don't fail if it's locked
try { if (Test-Path $logPath) { Clear-Content $logPath -ErrorAction SilentlyContinue } } catch {}

foreach ($target in $targets) {
    $pluginDir = $target.FullName
    $sourceDir = "c:\Users\may\.gemini\antigravity\scratch\2\out"
    Write-Host "Updating plugin at: $pluginDir"
    
    if (Test-Path "$sourceDir\aimp_terabox.dll") {
        Copy-Item "$sourceDir\aimp_terabox.dll" -Destination "$pluginDir\aimp_terabox.dll" -Force
        Copy-Item "$sourceDir\WebView2Loader.dll" -Destination "$pluginDir\WebView2Loader.dll" -Force
    }

    Write-Host "Resetting AList password to 'admin'..."
    $alistExe = Join-Path $pluginDir "alist.exe"
    $dataPath = Join-Path $pluginDir "data"
    if (Test-Path $alistExe) {
        Start-Process -FilePath $alistExe -ArgumentList "admin", "set", "admin", "--data", "`"$dataPath`"" -Wait -NoNewWindow
    }

    $configPath = Join-Path $pluginDir "config.ini"
    if (Test-Path $configPath) {
        Write-Host "Updating config.ini..."
        $content = Get-Content $configPath
        if ($content -notmatch "\[AList\]") {
            $content += "`r`n[AList]`r`nUser=admin`r`nPass=admin`r`nPort=5244"
        } else {
            $content = $content -replace "User=.*", "User=admin"
            $content = $content -replace "Pass=.*", "Pass=admin"
        }
        Set-Content $configPath $content
    }
}

Write-Host "Done! All instances updated. Please start AIMP manually."
