$out = @()
$out += '=== OpenVSP driver service ==='
$out += (sc.exe query OpenVSP 2>&1 | Out-String)

$out += '=== OpenVSP devices ==='
$out += (Get-PnpDevice | Where-Object { $_.InstanceId -match 'OPENVSP' } |
    Select-Object FriendlyName,InstanceId,Status,Problem | Format-Table -AutoSize | Out-String)

$out += '=== java processes (non-lsp) ==='
$out += (Get-Process -Name java -ErrorAction SilentlyContinue |
    Where-Object { $_.Id -notin @(10132, 25968) } |
    Select-Object Id,ProcessName | Format-Table -AutoSize | Out-String)

$out += '=== TCP listeners 9100/9191 ==='
$out += (Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue |
    Where-Object { $_.LocalPort -in @(9100, 9191) } |
    Select-Object LocalAddress,LocalPort,OwningProcess | Format-Table -AutoSize | Out-String)

$out -join "`n" | Set-Content -Path (Join-Path $PSScriptRoot 'diag-state.txt') -Encoding UTF8
Write-Output 'done'
