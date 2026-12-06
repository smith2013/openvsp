$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$gcc = Get-Command gcc -ErrorAction SilentlyContinue
if (-not $gcc) { throw "gcc not found. Install MSYS2/MinGW-w64 or run tests/ring_buffer_test.c in your C test environment." }
$exe = Join-Path $root "tests\ring_buffer_test.exe"
& gcc -std=c17 -Wall -Wextra -I (Join-Path $root "tests\stubs") (Join-Path $root "tests\ring_buffer_test.c") -o $exe
if ($LASTEXITCODE -ne 0) { throw "gcc compile failed: $LASTEXITCODE" }
& $exe
if ($LASTEXITCODE -ne 0) { throw "ring buffer test failed: $LASTEXITCODE" }
