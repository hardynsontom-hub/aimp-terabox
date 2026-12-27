$target = Get-ChildItem -Path "F:\Soft" -Recurse -Directory -Filter "aimp_terabox" | Select-Object -First 1
if ($null -eq $target) { 
    Write-Error "Could not find aimp_terabox directory in F:\Soft"
    exit 1
}
$pluginDir = $target.FullName
$sourceDir = "c:\Users\may\.gemini\antigravity\scratch\2\out"

Write-Host "Target Directory: $pluginDir"

Write-Host "Stopping AIMP and AList..."
Get-Process AIMP -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process alist -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 2

Write-Host "Updating plugin files..."
Copy-Item "$sourceDir\aimp_terabox.dll" -Destination "$pluginDir\aimp_terabox.dll" -Force
Copy-Item "$sourceDir\WebView2Loader.dll" -Destination "$pluginDir\WebView2Loader.dll" -Force

Write-Host "Resetting AList password to 'admin'..."
$alistExe = Join-Path $pluginDir "alist.exe"
$dataPath = Join-Path $pluginDir "data"
& $alistExe admin set admin --data $dataPath

Write-Host "Done! Please start AIMP manually."
