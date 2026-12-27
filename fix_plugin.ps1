$pluginDir = "F:\Soft\Плеер\aimp_5.40.2683_w64_no-installer\AIMP\Plugins\aimp_terabox"
$sourceDir = "c:\Users\may\.gemini\antigravity\scratch\2\out"

Write-Host "Stopping AIMP and AList..."
Stop-Process -Name AIMP -Force -ErrorAction SilentlyContinue
Stop-Process -Name alist -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 2

Write-Host "Updating plugin files..."
Copy-Item "$sourceDir\aimp_terabox.dll" -Destination "$pluginDir\aimp_terabox.dll" -Force
Copy-Item "$sourceDir\WebView2Loader.dll" -Destination "$pluginDir\WebView2Loader.dll" -Force

Write-Host "Resetting AList password to 'admin'..."
Start-Process -FilePath "$pluginDir\alist.exe" -ArgumentList "admin", "set", "admin", "--data", "$pluginDir\data" -Wait -NoNewWindow

Write-Host "Done! Please start AIMP manually."
