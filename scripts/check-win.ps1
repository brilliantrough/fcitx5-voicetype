# Requires x64 MSVC, Rust MSVC, CMake and Python with websockets.sync.
$ErrorActionPreference = 'Stop'
function Run([string]$program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}

Push-Location (Join-Path $PSScriptRoot '..')
$previous = $env:CARGO_NET_OFFLINE
try {
    $env:CARGO_NET_OFFLINE = 'true'
    Run python @('-I', 'scripts/checks/check_assets.py', '--self-test')
    Run cargo @('fmt', '--all', '--', '--check')
    Run cargo @('clippy', '--locked', '--all-targets', '--', '-D', 'warnings')
    Run cargo @('test', '--locked')
    Run cmake @('-S', '.', '-B', 'build-win-fixture', '-A', 'x64', '-DVOICETYPE_FIXTURE=ON')
    Run cmake @('--build', 'build-win-fixture', '--config', 'Release', '--target', 'check-win-session')
    Run python @('-B', '-O', 'scripts/check_win_core.py', 'build-win-fixture/Release/check-win-session.exe')
    # M3: run check-skins.exe here with QT_QPA_PLATFORM=offscreen.
    Write-Host 'PASS: Windows offline gate (no live microphone, desktop injection or paid calls)'
} finally {
    $env:CARGO_NET_OFFLINE = $previous
    Pop-Location
}
