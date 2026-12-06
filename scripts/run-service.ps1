# Run the OpenVSP single-port bridge service.
#
# Prerequisites:
#   * The driver must be installed (driver\scripts\install-dev.ps1) and
#     test-signing must be enabled for the test-signed driver to load.
#   * A Java 21 runtime must be available (java.exe on PATH or JAVA_HOME).
#
# The control device ACL is SYSTEM/Administrators only, so this script
# re-launches itself elevated (UAC prompt) when not already running as
# administrator.
#
# Usage:
#     powershell -ExecutionPolicy Bypass -File scripts\run-service.ps1 [-Config path\to\openvsp.json]
param(
    [string]$Config = (Join-Path (Split-Path -Parent $PSScriptRoot) 'config\openvsp.json')
)
$ErrorActionPreference = 'Stop'

$projectRoot = Split-Path -Parent $PSScriptRoot
$jar = Join-Path $projectRoot 'target\openvsp-single-port-0.9.0.jar'

if (-not (Test-Path $jar)) {
    throw "Jar not found: $jar. Run 'mvn -f `"$projectRoot\pom.xml`" package' first."
}
if (-not (Test-Path $Config)) {
    throw "Config not found: $Config"
}

# --- Elevation guard -----------------------------------------------------
# The control device is restricted to SYSTEM/Administrators. Relaunch elevated
# if the current process is not already elevated.
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    $scriptPath = $PSCommandPath
    $configArg = $Config
    try {
        $proc = Start-Process -FilePath 'powershell.exe' -Verb RunAs -Wait `
            -ArgumentList @(
                '-NoProfile',
                '-ExecutionPolicy', 'Bypass',
                '-File', "`"$scriptPath`"",
                '-Config', "`"$configArg`""
            )
        exit $proc.ExitCode
    } catch {
        throw "Elevation was cancelled or failed: $($_.Exception.Message)"
    }
}

# Prefer an explicit JDK 21 (matches pom.xml maven.compiler.release=21) over
# whatever happens to be first on PATH (which may be a newer JDK).
$jdk21Candidates = @(
    'C:\Program Files\Eclipse Adoptium\jdk-21.0.3.9-hotspot\bin\java.exe',
    'C:\Program Files\Eclipse Adoptium\jdk-21.0.4.7-hotspot\bin\java.exe'
)
$java = $null
foreach ($candidate in $jdk21Candidates) {
    if (Test-Path $candidate) { $java = $candidate; break }
}
if (-not $java -and $env:JAVA_HOME) {
    $java = Join-Path $env:JAVA_HOME 'bin\java.exe'
}
if (-not $java) {
    $java = (Get-Command java.exe -ErrorAction SilentlyContinue).Source
}
if (-not $java -or -not (Test-Path $java)) {
    throw 'Java 21 runtime not found. Install a JDK or set JAVA_HOME.'
}

# JNA performs native access; suppress the warning and keep it working on
# Java releases that require the flag explicitly.
& $java --enable-native-access=ALL-UNNAMED -jar $jar $Config
exit $LASTEXITCODE
