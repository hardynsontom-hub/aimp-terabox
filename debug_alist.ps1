$target = Get-ChildItem -Path "F:\Soft" -Recurse -Directory -Filter "aimp_terabox" | Where-Object { $_.FullName -like "*\Plugins\*"} | Select-Object -First 1
if ($null -eq $target) { exit 1 }
$pluginDir = $target.FullName
$alistExe = Join-Path $pluginDir "alist.exe"
$dataPath = Join-Path $pluginDir "data"

Write-Host "Cleaning up AList..."
Get-Process alist -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 2

Write-Host "Setting password to 'admin'..."
& $alistExe admin set admin --data $dataPath

Write-Host "Starting AList server..."
Start-Process -FilePath $alistExe -ArgumentList "server", "--data", "`"$dataPath`"" -WindowStyle Hidden
Start-Sleep -Seconds 5

Write-Host "Testing login..."
$loginUrl = "http://127.0.0.1:5244/api/auth/login"
$body = @{
    username = "admin"
    password = "admin"
} | ConvertTo-Json

try {
    $resp = Invoke-RestMethod -Uri $loginUrl -Method Post -Body $body -ContentType "application/json"
    Write-Host "Login SUCCESS! Response: " ($resp | ConvertTo-Json -Compress)
} catch {
    Write-Host "Login FAILED! Error: $($_.Exception.Message)"
    if ($_.Exception.Response) {
        $reader = New-Object System.IO.StreamReader($_.Exception.Response.GetResponseStream())
        $err = $reader.ReadToEnd()
        Write-Host "Server response: $err"
    }
}
