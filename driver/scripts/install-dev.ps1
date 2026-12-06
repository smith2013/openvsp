# Run from an elevated PowerShell. The driver package must already be staged
# and test-signed by stage-dev.ps1, and test-signing must be enabled.
#
# Two INF files are imported:
#   * OpenVSP.inf     - Class=System, the bus enumerator (Root\OPENVSPBUS)
#   * OpenVSPPort.inf - Class=Ports,  the dynamic COM child (Root\OPENVSPPORT)
#
# Usage:
#     powershell -ExecutionPolicy Bypass -File install-dev.ps1
$ErrorActionPreference = 'Stop'
$stage = Join-Path $PSScriptRoot '..\staging'
$busInf = (Resolve-Path (Join-Path $stage 'OpenVSP.inf')).Path
$portInf = (Resolve-Path (Join-Path $stage 'OpenVSPPort.inf')).Path

# ---- Locate devcon.exe in the WDK Tools directory -------------------------
$toolsRoot = 'C:\Program Files (x86)\Windows Kits\10\Tools'
$devcon = $null
foreach ($v in @('10.0.28000.0', '10.0.26100.0', '10.0.22621.0')) {
    $candidate = Join-Path $toolsRoot "$v\x64\devcon.exe"
    if (Test-Path $candidate) { $devcon = $candidate; break }
}
if (-not $devcon) { throw 'devcon.exe not found in WDK Tools (x64).' }

pnputil.exe /add-driver $busInf
if ($LASTEXITCODE -ne 0) { throw "pnputil failed on OpenVSP.inf: $LASTEXITCODE" }

pnputil.exe /add-driver $portInf
if ($LASTEXITCODE -ne 0) { throw "pnputil failed on OpenVSPPort.inf: $LASTEXITCODE" }

& $devcon install $busInf 'Root\OPENVSPBUS'
if ($LASTEXITCODE -ne 0) { throw "devcon install failed: $LASTEXITCODE" }

Write-Host 'Bus enumerator installed. Create ports at runtime via IOCTL_OPENVSP_CREATE_PORT.'
Write-Host 'Each created port appears in Device Manager > Ports (COM & LPT).'
