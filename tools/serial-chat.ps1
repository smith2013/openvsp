param(
    [string]$PortName = 'COM10',
    [int]$BaudRate = 9600
)

# Serial peer for OpenVSP bridge demo.
# Opens the virtual COM port exposed by the driver and exchanges line-based
# text with the TCP peer. Run this in one terminal and tools/tcp-chat.ps1
# in another terminal.

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System

$port = [System.IO.Ports.SerialPort]::new(
    $PortName,
    $BaudRate,
    [System.IO.Ports.Parity]::None,
    8,
    [System.IO.Ports.StopBits]::One
)
$port.ReadTimeout = 200
$port.WriteTimeout = 2000
$port.Handshake = [System.IO.Ports.Handshake]::None
$port.Open()
$port.DiscardInBuffer()
$port.DiscardOutBuffer()

$enc = [System.Text.Encoding]::UTF8
$lineBuf = [System.Text.StringBuilder]::new()

[Console]::WriteLine(('Serial peer opened: {0} @ {1}  (type "exit" + Enter to quit)' -f $PortName, $BaudRate))
[Console]::Write('you> ')

$running = $true
while ($running) {
    # Drain incoming serial data from the bridge.
    if ($port.BytesToRead -gt 0) {
        $text = $port.ReadExisting().Trim()
        if ($text.Length -gt 0) {
            [Console]::WriteLine()
            [Console]::WriteLine('[SER] ' + $text)
            [Console]::Write('you> ' + $lineBuf.ToString())
        }
    }

    # Read console input one key at a time so both directions run in one loop.
    if ([Console]::KeyAvailable) {
        $key = [Console]::ReadKey($true)
        if ($key.Key -eq [System.ConsoleKey]::Enter) {
            [Console]::WriteLine()
            $line = $lineBuf.ToString()
            $null = $lineBuf.Clear()
            if ($line -eq 'exit') {
                $running = $false
            } elseif ($line.Length -gt 0) {
                $bytes = $enc.GetBytes($line + "`r`n")
                $port.Write($bytes, 0, $bytes.Length)
            }
            if ($running) { [Console]::Write('you> ') }
        }
        elseif ($key.Key -eq [System.ConsoleKey]::Backspace) {
            if ($lineBuf.Length -gt 0) {
                $lineBuf.Length -= 1
                [Console]::Write("`b `b")
            }
        }
        else {
            $ch = $key.KeyChar
            if ($ch -ne [char]0 -and -not [char]::IsControl($ch)) {
                $null = $lineBuf.Append($ch)
                [Console]::Write($ch)
            }
        }
    }
    else {
        Start-Sleep -Milliseconds 30
    }
}

if ($port.IsOpen) { $port.Close() }
$port.Dispose()
[Console]::WriteLine('Serial peer closed.')
