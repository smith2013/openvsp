param([string]$PortName = 'COM10')

$ErrorActionPreference = 'Continue'

$src = @"
using System;
using System.Runtime.InteropServices;
public static class Native {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    public static extern IntPtr CreateFile(string name, uint access, uint share, IntPtr sa, uint creation, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool DeviceIoControl(IntPtr h, uint code, IntPtr inBuf, uint inLen, IntPtr outBuf, uint outLen, out uint returned, IntPtr overlapped);
}
"@

Add-Type -TypeDefinition $src

$GENERIC_READ  = 0x80000000
$GENERIC_WRITE = 0x40000000
$OPEN_EXISTING = 3
$FILE_FLAG_OVERLAPPED = 0x40000000

function Show-Ioctl([IntPtr]$h, [uint32]$code, [string]$name, [int]$outSize) {
    $out = [Runtime.InteropServices.Marshal]::AllocHGlobal($outSize)
    $returned = [uint32]0
    $ok = [Native]::DeviceIoControl($h, $code, [IntPtr]::Zero, 0, $out, [uint32]$outSize, [ref]$returned, [IntPtr]::Zero)
    if ($ok) {
        $bytes = New-Object byte[] $outSize
        [Runtime.InteropServices.Marshal]::Copy($out, $bytes, 0, $outSize)
        $hex = ($bytes[0..([Math]::Min(7, $outSize-1))] | ForEach-Object { $_.ToString('X2') }) -join ' '
        Write-Host ("{0,-24} OK   returned={1,3} bytes=[{2}]" -f $name, $returned, $hex)
    } else {
        $err = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        Write-Host ("{0,-24} FAIL err={1} (0x{1:X8}) returned={2}" -f $name, $err, $returned)
    }
    [Runtime.InteropServices.Marshal]::FreeHGlobal($out)
}

Write-Host "=== Raw CreateFile + serial IOCTL probe: $PortName ==="
$access = [uint32]($GENERIC_READ -bor $GENERIC_WRITE)
$h = [Native]::CreateFile("\\.\$PortName",
    $access, 0, [IntPtr]::Zero,
    $OPEN_EXISTING, $FILE_FLAG_OVERLAPPED, [IntPtr]::Zero)

if ($h -eq [IntPtr]::new(-1) -or $h -eq [IntPtr]::Zero) {
    $err = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
    Write-Host "CreateFile FAILED err=$err (0x$($err.ToString('X8')))"
    exit 1
}

Write-Host ("CreateFile OK (handle=0x{0:X})" -f $h.ToInt64())
# FILE_DEVICE_SERIAL_PORT=0x1B, METHOD_BUFFERED=0, FILE_ANY_ACCESS=0
Show-Ioctl $h 0x1B0050 'GET_BAUD_RATE(20)' 8
Show-Ioctl $h 0x1B0054 'GET_LINE_CONTROL(21)' 8
Show-Ioctl $h 0x1B0058 'GET_CHARS(22)' 8
Show-Ioctl $h 0x1B0060 'GET_HANDFLOW(24)' 16
Show-Ioctl $h 0x1B0094 'GET_MODEM_CONTROL(37)' 4
Show-Ioctl $h 0x1B0078 'GET_DTRRTS(30)' 4

[Native]::CloseHandle($h) | Out-Null
Write-Host "=== done ==="
