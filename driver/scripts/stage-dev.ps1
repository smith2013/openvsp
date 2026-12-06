# Stage the built driver + INFs into a single package directory, generate a
# catalog with Inf2Cat, and test-sign every catalog with a locally generated
# self-signed code-signing certificate. Requires an elevated PowerShell and
# the WDK (inf2cat.exe, signtool.exe).
#
# The machine must be running with test-signing enabled before a test-signed
# driver will load:
#     bcdedit /set testsigning on      (then reboot)
#
# The generated certificate is installed into the LOCAL MACHINE
# "Trusted Root Certification Authorities" and "Trusted Publishers" stores,
# which is required for kernel-mode signature validation.
#
# The bus enumerator (Class=System) and the child COM port (Class=Ports) are
# described by two separate INF files; a single INF can only declare one Class.
#
# Usage:
#     powershell -ExecutionPolicy Bypass -File stage-dev.ps1 [-Configuration Release]
param(
    [ValidateSet("Debug", "Release")][string]$Configuration = "Release"
)
$ErrorActionPreference = 'Stop'

$driverRoot = Split-Path -Parent $PSScriptRoot        # driver/
$sys = Join-Path $driverRoot "bin\x64\$Configuration\OpenVSP.sys"
$installerDir = Join-Path $driverRoot 'installer'
$stage = Join-Path $driverRoot 'staging'

$infNames = @('OpenVSP.inf', 'OpenVSPPort.inf')

if (-not (Test-Path $sys)) {
    throw "Build output not found: $sys. Run scripts\build-driver.ps1 first."
}

# ---- Locate WDK tools -----------------------------------------------------
$kitsRoot = 'C:\Program Files (x86)\Windows Kits\10'
if (-not (Test-Path $kitsRoot)) { throw 'Windows Kits root not found.' }

$binBase = Join-Path $kitsRoot 'bin'
$toolVer = $null
foreach ($v in @('10.0.28000.0', '10.0.26100.0', '10.0.22621.0')) {
    if (Test-Path (Join-Path $binBase "$v\x86\Inf2Cat.exe")) { $toolVer = $v; break }
}
if (-not $toolVer) { throw 'Inf2Cat.exe not found in any installed WDK.' }

$inf2cat = Join-Path $binBase "$toolVer\x86\Inf2Cat.exe"
$signtool = Join-Path $binBase "$toolVer\x64\signtool.exe"
if (-not (Test-Path $signtool)) { $signtool = Join-Path $binBase "$toolVer\x86\signtool.exe" }
if (-not (Test-Path $signtool)) { throw 'signtool.exe not found in WDK.' }

$stampinf = Join-Path $binBase "$toolVer\x64\stampinf.exe"
if (-not (Test-Path $stampinf)) { throw 'stampinf.exe not found in WDK.' }

# ---- Stage the binary next to stamped INFs --------------------------------
# Reset the staging directory so stale catalogs/INFs from earlier runs cannot
# be picked up by Inf2Cat or confuse signing.
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Get-ChildItem $stage -File -ErrorAction SilentlyContinue | Remove-Item -Force

Copy-Item $sys (Join-Path $stage 'OpenVSP.sys') -Force

# stampinf processes each -f INF in place (no separate output path), so copy
# each source INF into the staging directory first, then stamp it there. -x
# removes the coinstaller tag and performs $KMDFVERSION$ replacement.
# Use the UTC date for DriverVer. stampinf's -d "*" uses the local date, which
# can be one day AHEAD of UTC (e.g. just after midnight KST); Inf2Cat then
# rejects the INF as "postdated DriverVer not allowed". Pin it to UTC.
# InvariantCulture is required so the '/' separators are preserved.
$utcDate = (Get-Date).ToUniversalTime().ToString('MM/dd/yyyy', [System.Globalization.CultureInfo]::InvariantCulture)
foreach ($name in $infNames) {
    $stagedInf = Join-Path $stage $name
    Copy-Item (Join-Path $installerDir $name) $stagedInf -Force
    & $stampinf -d $utcDate -a "amd64" -v "*" -k "1.15" -x -f $stagedInf
    if ($LASTEXITCODE -ne 0) { throw "stampinf failed on $name`: $LASTEXITCODE" }
    if (-not (Test-Path $stagedInf)) { throw "stampinf did not produce $name." }
}

# ---- Generate catalogs ----------------------------------------------------
# Inf2Cat processes all INF files in the staging directory and produces one
# catalog per INF (named by each INF's CatalogFile directive).
& $inf2cat /driver:$stage /os:10_19H1_X64 /verbose
if ($LASTEXITCODE -ne 0) { throw "Inf2Cat failed: $LASTEXITCODE" }

$cats = @(Get-ChildItem $stage -Filter '*.cat')
if ($cats.Count -eq 0) { throw 'Catalog was not generated (no .cat file present).' }

# ---- Create a self-signed code-signing certificate (if absent) ------------
$certName = 'OpenVSP Test Cert'
$cert = Get-ChildItem Cert:\LocalMachine\My -ErrorAction SilentlyContinue |
    Where-Object { $_.Subject -eq "CN=$certName" -and $_.HasPrivateKey } |
    Select-Object -First 1
if (-not $cert) {
    $cert = New-SelfSignedCertificate `
        -Type CodeSigningCert `
        -Subject "CN=$certName" `
        -CertStoreLocation Cert:\LocalMachine\My `
        -KeyExportPolicy Exportable `
        -NotAfter (Get-Date).AddYears(10)
    if (-not $cert) { throw 'Failed to create the test code-signing certificate.' }
}

# ---- Install the certificate into the trust stores required by the OS -----
$cerPath = Join-Path $stage 'OpenVSPTest.cer'
Export-Certificate -Cert $cert -FilePath $cerPath -Force | Out-Null
Import-Certificate -FilePath $cerPath -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
Import-Certificate -FilePath $cerPath -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null

# ---- Test-sign every catalog ---------------------------------------------
foreach ($cat in $cats) {
    & $signtool sign /sm /fd SHA256 /s My /n "$certName" $cat.FullName
    if ($LASTEXITCODE -ne 0) { throw "Signtool failed on catalog $($cat.Name): $LASTEXITCODE" }
}

Write-Host "Staged and test-signed at $stage"
Write-Host ('Catalogs: ' + (($cats | ForEach-Object { $_.Name }) -join ', '))
Write-Host ''
Write-Host 'Next steps:'
Write-Host '  1. Enable test signing (once, requires reboot):  bcdedit /set testsigning on'
Write-Host '  2. Install the driver:  driver\scripts\install-dev.ps1'