param(
    [string]$ComPort = 'COM5',
    [string]$TcpHost = '127.0.0.1',
    [int]$TcpPort = 9100,
    [int]$BaudRate = 9600
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System

# ---------------------------------------------------------------------------
# OpenVSP TCP <-> COM round-trip verification.
# The bridge service (SERVER mode) listens on $TcpHost:$TcpPort and bridges it
# to the virtual COM port $ComPort. This script:
#   1. Connects a TCP client to the bridge.
#   2. Opens $ComPort as a .NET SerialPort.
#   3. Sends COM -> TCP and verifies the bytes arrive on the TCP socket.
#   4. Sends TCP -> COM and verifies the bytes arrive on the serial port.
# ---------------------------------------------------------------------------

$tcp = [System.Net.Sockets.TcpClient]::new()
try {
    $tcp.Connect($TcpHost, $TcpPort)
} catch {
    throw "TCP connect to ${TcpHost}:${TcpPort} failed: $($_.Exception.Message)"
}
$tcpStream = $tcp.GetStream()
$tcpStream.ReadTimeout = 4000
Write-Host "TCP connected to ${TcpHost}:${TcpPort}"

$port = [System.IO.Ports.SerialPort]::new(
    $ComPort, $BaudRate,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
)
$port.ReadTimeout = 4000
$port.WriteTimeout = 2000
$port.Handshake = [System.IO.Ports.Handshake]::None

try {
    $port.Open()
    Write-Host "COM $ComPort opened."

    # Clear any bytes left in the driver ring from a previous run so the
    # round-trip assertion below starts from a clean, deterministic state.
    $port.DiscardInBuffer()
    $port.DiscardOutBuffer()
    Start-Sleep -Milliseconds 300

    # --- 1) COM -> TCP -----------------------------------------------------
    $comToTcp = [System.Text.Encoding]::ASCII.GetBytes('COM-TO-TCP-12345')
    $port.Write($comToTcp, 0, $comToTcp.Length)
    $rx = [byte[]]::new($comToTcp.Length)
    $read = 0
    while ($read -lt $comToTcp.Length) {
        $n = $tcpStream.Read($rx, $read, $comToTcp.Length - $read)
        if ($n -le 0) { break }
        $read += $n
    }
    $rxText = [System.Text.Encoding]::ASCII.GetString($rx, 0, $read)
    if ($rxText -eq 'COM-TO-TCP-12345') {
        Write-Host "PASS: COM->TCP  (TCP received: [$rxText])"
    } else {
        throw "COM->TCP mismatch: got [$rxText]"
    }

    # --- 2) TCP -> COM -----------------------------------------------------
    $tcpToCom = [System.Text.Encoding]::ASCII.GetBytes('TCP-TO-COM-54321')
    $tcpStream.Write($tcpToCom, 0, $tcpToCom.Length)
    $rxCom = [byte[]]::new($tcpToCom.Length)
    $readCom = 0
    while ($readCom -lt $tcpToCom.Length) {
        $b = $port.ReadByte()
        if ($b -lt 0) { break }
        $rxCom[$readCom] = [byte]$b
        $readCom++
    }
    $rxComText = [System.Text.Encoding]::ASCII.GetString($rxCom, 0, $readCom)
    if ($rxComText -eq 'TCP-TO-COM-54321') {
        Write-Host "PASS: TCP->COM  (COM received: [$rxComText])"
    } else {
        throw "TCP->COM mismatch: got [$rxComText]"
    }

    Write-Host 'ROUND-TRIP PASS: serial <-> TCP bridging works in both directions.'
}
finally {
    if ($port.IsOpen) { $port.Close() }
    $port.Dispose()
    $tcpStream.Dispose()
    $tcp.Close()
}
