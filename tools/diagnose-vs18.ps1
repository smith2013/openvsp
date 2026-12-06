# OpenVSP VS18 / WDK diagnostic script
# Purpose: report VS 18 (2026) instances, WDK/SDK kit versions,
# and whether the "Windows Driver Kit" individual component is installed.
$ErrorActionPreference = 'SilentlyContinue'

Write-Host '==== [1] Visual Studio instances (vswhere) ===='
$vswhere = Join-Path $env:ProgramFiles '(x86)\Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path $vswhere) {
    & $vswhere -all -products * -format json | ConvertFrom-Json | ForEach-Object {
        [PSCustomObject]@{
            Path        = $_.installationPath
            Version     = $_.installationVersion
            Product     = $_.productId
            DisplayName = $_.displayName
            ChannelId   = $_.channelId
        }
    } | Format-List
} else {
    Write-Host 'vswhere.exe not found'
}

Write-Host '==== [2] WDK VS integration in VS 18 (driver toolset / BuildCustomizations) ===='
$vs18paths = @(
    'C:\Program Files\Microsoft Visual Studio\18\Community',
    'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools'
)
foreach ($base in $vs18paths) {
    Write-Host "--- $base ---"
    if (Test-Path $base) {
        $toolsetDir = Join-Path $base 'MSBuild\Microsoft\VC\v180\Platforms\x64\PlatformToolsets'
        Write-Host "PlatformToolsets dir exists: $(Test-Path $toolsetDir)"
        if (Test-Path $toolsetDir) {
            Get-ChildItem $toolsetDir -Directory | Select-Object -ExpandProperty Name
        }
        $bcDir = Join-Path $base 'MSBuild\Microsoft\VC\v180\BuildCustomizations'
        Write-Host "BuildCustomizations dir:"
        if (Test-Path $bcDir) {
            Get-ChildItem $bcDir -Directory | Select-Object -ExpandProperty Name
        }
        # Check for driver-related ImportBefore files
        $importBefore = Join-Path $base 'MSBuild\Microsoft\VC\v180\Platforms\x64\ImportBefore\Default'
        Write-Host 'ImportBefore\Default WDK files:'
        if (Test-Path $importBefore) {
            Get-ChildItem $importBefore -Filter '*WDK*' | Select-Object -ExpandProperty Name
        }
    } else {
        Write-Host 'NOT FOUND'
    }
}

Write-Host '==== [3] Windows Kits (SDK / WDK) versions ===='
$kitsRoot = 'C:\Program Files (x86)\Windows Kits\10'
Write-Host '--- Include (SDK headers) ---'
if (Test-Path (Join-Path $kitsRoot 'Include')) {
    Get-ChildItem (Join-Path $kitsRoot 'Include') -Directory | Select-Object -ExpandProperty Name
}
Write-Host '--- Lib (SDK libs) ---'
if (Test-Path (Join-Path $kitsRoot 'Lib')) {
    Get-ChildItem (Join-Path $kitsRoot 'Lib') -Directory | Select-Object -ExpandProperty Name
}
Write-Host '--- Build (WDK build support) ---'
if (Test-Path (Join-Path $kitsRoot 'build')) {
    Get-ChildItem (Join-Path $kitsRoot 'build') -Directory | Select-Object -ExpandProperty Name
}

Write-Host '==== [4] KitsRoot10 registry value ===='
$kitsReg = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots' -ErrorAction SilentlyContinue
if ($kitsReg) {
    Write-Host "KitsRoot10 = $($kitsReg.KitsRoot10)"
} else {
    Write-Host 'registry key not found'
}

Write-Host '==== [5] WDK DriverKit component IDs (from cached vsman, if present) ===='
$vsman = Join-Path $env:TEMP 'vs18_VisualStudio.vsman'
if (Test-Path $vsman) {
    $text = Get-Content -LiteralPath $vsman -Raw
    $matches = [regex]::Matches($text, '.{0,60}DriverKit.{0,60}')
    $seen = @{}
    foreach ($m in $matches) {
        $val = $m.Value.Trim()
        if (-not $seen.ContainsKey($val)) {
            $seen[$val] = $true
            Write-Host $val
        }
    }
} else {
    Write-Host "vsman not found at $vsman"
}
