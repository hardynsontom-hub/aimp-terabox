# Build Script for AIMP TeraBox Plugin (x86)

$possiblePaths = @(
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools",
    "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community",
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2019\BuildTools",
    "${env:ProgramFiles}\Microsoft Visual Studio\2022"
)

$msbuild = $null
foreach ($path in $possiblePaths) {
    if (Test-Path $path) {
        $found = Get-ChildItem -Path $path -Filter "MSBuild.exe" -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) { $msbuild = $found.FullName; break }
    }
}
if (-not $msbuild) { $msbuild = Get-Command msbuild -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source }
if (-not $msbuild) { Write-Error "MSBuild not found!"; exit 1 }

Write-Host "Using MSBuild: $msbuild" -ForegroundColor Cyan

# Find SDK
$sdkFolder = Get-ChildItem -Directory -Filter "aimp_sdk*" | Select-Object -First 1
if ($null -eq $sdkFolder) { Write-Error "SDK folder not found!"; exit 1 }

# COPY ALL HEADERS TO PROJECT ROOT
Write-Host "Copying all headers from $($sdkFolder.Name) to project root..." -ForegroundColor Gray
Get-ChildItem -Path $sdkFolder.FullName -Filter "*.h" -Recurse | Copy-Item -Destination "." -Force -ErrorAction SilentlyContinue

# NuGet for WebView2
if (-not (Test-Path "nuget.exe")) {
    Invoke-WebRequest -Uri "https://dist.nuget.org/win-x86-commandline/latest/nuget.exe" -OutFile "nuget.exe"
}
.\nuget.exe install Microsoft.Web.WebView2 -OutputDirectory packages -ExcludeVersion

$wv2Include = Get-ChildItem -Path "packages" -Filter "WebView2.h" -Recurse | Select-Object -First 1 -ExpandProperty DirectoryName
# For Win32, find x86 lib
$wv2Lib = Get-ChildItem -Path "packages" -Filter "WebView2Loader.dll.lib" -Recurse | Where-Object { $_.FullName -like "*\x86\*" } | Select-Object -First 1 -ExpandProperty DirectoryName

# Run Build
Write-Host "Starting Build (Win32 Release)..." -ForegroundColor Green
&$msbuild aimp_terabox.vcxproj /p:Configuration=Release /p:Platform=Win32 /p:AimpSdkPath="." /p:WebView2Include="$wv2Include" /p:WebView2Lib="$wv2Lib" /t:Rebuild

if ($LASTEXITCODE -eq 0) {
    # Copy WebView2Loader.dll to out folder
    $wv2Dll = Get-ChildItem -Path "packages" -Filter "WebView2Loader.dll" -Recurse | Where-Object { $_.FullName -like "*\x86\*" } | Select-Object -First 1
    if ($wv2Dll) {
        if (-not (Test-Path "out_x86")) { New-Item -ItemType Directory "out_x86" }
        Copy-Item "out\aimp_terabox.dll" -Destination "out_x86\aimp_terabox.dll"
        Copy-Item $wv2Dll.FullName -Destination "out_x86\"
        Write-Host "Result in out_x86\aimp_terabox.dll" -ForegroundColor Green
    }
}
else {
    Write-Host "[ ERROR ] BUILD FAILED!" -ForegroundColor Red
}
