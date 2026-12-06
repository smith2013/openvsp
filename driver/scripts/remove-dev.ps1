# Run elevated. Removes the root-enumerated OpenVSP bus and any dynamic COM
# port devices, then (best-effort) deletes every imported OpenVSP driver package
# so stale Class=System packages cannot shadow the new Class=Ports package.
#
# Usage:
#     powershell -ExecutionPolicy Bypass -File remove-dev.ps1
$ErrorActionPreference = 'Continue'

$toolsRoot = 'C:\Program Files (x86)\Windows Kits\10\Tools'
$devcon = $null
foreach ($v in @('10.0.28000.0', '10.0.26100.0', '10.0.22621.0')) {
    $candidate = Join-Path $toolsRoot "$v\x64\devcon.exe"
    if (Test-Path $candidate) { $devcon = $candidate; break }
}
if (-not $devcon) { throw 'devcon.exe not found in WDK Tools (x64).' }

# Remove child COM ports first, then the bus enumerator. A non-zero exit code is
# expected when no matching device exists, so ignore it here.
& $devcon remove 'Root\OPENVSPPORT' | Out-Host
& $devcon remove 'Root\OPENVSPBUS' | Out-Host

# Best-effort cleanup of every imported OpenVSP driver package.
$oemInfs = Get-ChildItem 'C:\WINDOWS\INF\oem*.inf' -ErrorAction SilentlyContinue |
    Where-Object { Select-String -Path $_.FullName -Pattern 'OPENVSP' -Quiet }
foreach ($inf in $oemInfs) {
    & pnputil.exe /delete-driver $inf.Name /force | Out-Host
}

Write-Host 'OpenVSP devices and driver packages removed.'
