param(
    [string]$PortName = 'COM10',
    [int]$BaudRate = 9600,
    [int]$ReadTimeoutMs = 700,
    [string]$ProbeText = 'OPENVSP-PROBE'
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System

$port = [System.IO.Ports.SerialPort]::new(
    $PortName, $BaudRate,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
)
$port.ReadTimeout = $ReadTimeoutMs
$port.WriteTimeout = 2000
$port.Handshake = [System.IO.Ports.Handshake]::None
$receivedEvent = [System.Threading.ManualResetEventSlim]::new($false)
$port.add_DataReceived({ param($sender, $eventArgs) $receivedEvent.Set() })

try {
    Write-Host "Opening $PortName ..."
    $port.Open()
    Write-Host 'PASS: COM port opened.'

    Write-Host "Checking read timeout ($ReadTimeoutMs ms) with no expected input ..."
    $timeoutObserved = $false
    try { [void]$port.ReadByte() }
    catch [System.TimeoutException] { $timeoutObserved = $true }
    if (-not $timeoutObserved) {
        Write-Warning 'Read returned before timeout. Incoming data may already be present.'
    } else {
        Write-Host 'PASS: ReadTimeout surfaced as TimeoutException.'
    }

    Write-Host "Writing probe text: $ProbeText"
    $port.Write($ProbeText)
    Write-Host 'PASS: COM Write completed. Check the connected TCP peer for the probe.'

    Write-Host 'Waiting up to 5 seconds for inbound data (DataReceived / WAIT_ON_MASK path) ...'
    if ($receivedEvent.Wait(5000)) {
        $available = $port.BytesToRead
        $data = if ($available -gt 0) { $port.ReadExisting() } else { '' }
        Write-Host "PASS: DataReceived event observed. BytesToRead=$available Data=[$data]"
    } else {
        Write-Warning 'No DataReceived event. Send bytes from the connected TCP peer and rerun.'
    }
}
finally {
    if ($port.IsOpen) { $port.Close() }
    $port.Dispose()
    $receivedEvent.Dispose()
}
