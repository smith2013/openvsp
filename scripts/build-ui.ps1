# Builds the Vue management UI into web/dist.
# Requires Node.js + npm. Runtime does NOT need Node (dist is static).
$ErrorActionPreference = "Stop"

$web = Join-Path $PSScriptRoot ".." "web"
if (-not (Test-Path (Join-Path $web "package.json"))) {
    throw "web/package.json 을 찾을 수 없습니다."
}

Push-Location $web
try {
    if (-not (Test-Path (Join-Path $web "node_modules"))) {
        Write-Host "Installing web dependencies..."
        if (Test-Path (Join-Path $web "package-lock.json")) {
            npm ci
        } else {
            npm install
        }
    }
    Write-Host "Building web UI..."
    npm run build
    if ($LASTEXITCODE -ne 0) {
        throw "npm run build 실패 (exit $LASTEXITCODE)"
    }
    Write-Host "Build complete: web/dist"
} finally {
    Pop-Location
}
