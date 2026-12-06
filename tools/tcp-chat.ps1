param(
    [string]$ServerHost = '127.0.0.1',
    [int]$ServerPort = 9100
)

# TCP peer for OpenVSP bridge demo.
# Connects to the bridge's TCP endpoint (SERVER mode) and exchanges
# line-based text with the serial peer. Run this in one terminal and
# tools/serial-chat.ps1 in another terminal.

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System

$client = [System.Net.Sockets.TcpClient]::new()
$client.Connect($ServerHost, $ServerPort)
$stream = $client.GetStream()
$enc = [System.Text.Encoding]::UTF8
$readBuf = [byte[]]::new(4096)
$lineBuf = [System.Text.StringBuilder]::new()

[Console]::WriteLine(('TCP peer connected: {0}:{1}  (type "exit" + Enter to quit)' -f $ServerHost, $ServerPort))
[Console]::Write('you> ')

$running = $true
while ($running) {
    # Drain incoming TCP data from the bridge.
    if ($stream.DataAvailable) {
        $n = $stream.Read($readBuf, 0, $readBuf.Length)
        if ($n -gt 0) {
            $text = $enc.GetString($readBuf, 0, $n).Trim()
            [Console]::WriteLine()
            [Console]::WriteLine('[TCP] ' + $text)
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
                $stream.Write($bytes, 0, $bytes.Length)
                $stream.Flush()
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

$stream.Dispose()
$client.Close()
[Console]::WriteLine('TCP peer closed.')
