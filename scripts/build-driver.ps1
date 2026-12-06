param(
    [ValidateSet("Debug","Release")][string]$Configuration = "Debug",
    [ValidateSet("x64")][string]$Platform = "x64"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$sln = Join-Path $root "driver\project\OpenVSPDriver.sln"
if (-not (Test-Path $sln)) { throw "Driver solution not found: $sln" }
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found. Install Visual Studio Build Tools with C++ build tools." }
$msbuild = & $vswhere -latest -products * -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild -or -not (Test-Path $msbuild)) {
    $fallback = Join-Path ${env:ProgramFiles} "Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe"
    if (Test-Path $fallback) { $msbuild = $fallback }
    else { throw "MSBuild.exe not found." }
}
Write-Host "Building $sln ($Configuration|$Platform)"
& $msbuild $sln /m "/p:Configuration=$Configuration" "/p:Platform=$Platform" /verbosity:minimal
if ($LASTEXITCODE -ne 0) { throw "Driver build failed: $LASTEXITCODE" }
