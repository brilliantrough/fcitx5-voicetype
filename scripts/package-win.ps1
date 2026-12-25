# Build and package VoiceType (Windows x64) into portable .zip, per-user Inno Setup
# .exe, and SHA256SUMS.txt in dist\, with optional Authenticode signing.
[CmdletBinding()]
param(
    [string]$QtPrefix = $(if ($env:QT_PREFIX) { $env:QT_PREFIX } else { 'D:\Qt\6.12.0\msvc2022_64' }),
    [string]$Version = '',
    [string]$SignCertPfx = '',
    [string]$SignCertPassword = '',
    [string]$SignCertThumbprint = '',
    [string]$TimestampUrl = 'http://timestamp.digicert.com',
    [string]$IsccPath = '',
    [switch]$SkipBuild,
    [switch]$AllowSkipInstaller
)
$ErrorActionPreference = 'Stop'

function Invoke-SignFile([string]$FilePath) {
    if (-not $SignCertPfx -and -not $SignCertThumbprint) { return }
    $signtool = Get-Command signtool.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
    if (-not $signtool) {
        $signtool = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\signtool.exe' -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if (-not $signtool) { throw 'signtool.exe not found in PATH or Windows SDK.' }
    $signArgs = @('sign', '/fd', 'SHA256', '/tr', $TimestampUrl, '/td', 'SHA256')
    if ($SignCertPfx) {
        $signArgs += @('/f', $SignCertPfx)
        if ($SignCertPassword) { $signArgs += @('/p', $SignCertPassword) }
    } else {
        $signArgs += @('/sha1', $SignCertThumbprint)
    }
    $signArgs += $FilePath
    Write-Host "Signing $FilePath ..."
    & $signtool @signArgs
    if ($LASTEXITCODE -ne 0) { throw "signtool failed for $FilePath ($LASTEXITCODE)" }
}

function Find-VsInstall {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $null }
    return & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}

function Find-MsvcCrtDir([string]$VsInstall) {
    if (-not $VsInstall) { return $null }
    return Get-ChildItem "$VsInstall\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Push-Location $repoRoot
try {
    if (-not $Version) {
        $cargoToml = Get-Content (Join-Path $repoRoot 'Cargo.toml') -Raw
        if ($cargoToml -match '(?m)^version\s*=\s*"([^"]+)"') {
            $Version = $Matches[1]
        } else {
            throw 'Could not determine version from Cargo.toml; pass -Version explicitly.'
        }
    }

    $deploy = Join-Path $QtPrefix 'bin\windeployqt6.exe'
    if (-not (Test-Path $deploy)) {
        throw "Missing windeployqt6.exe at $deploy. Pass -QtPrefix or set QT_PREFIX."
    }

    $vsInstall = Find-VsInstall
    if (-not $SkipBuild) {
        Write-Host '== 1. Configure & Build MSVC x64 Release =='
        $cmakeExe = Get-Command cmake -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
        if (-not $cmakeExe -and $vsInstall) {
            $candidate = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
            if (Test-Path $candidate) { $cmakeExe = $candidate }
        }
        if (-not $cmakeExe) { throw 'cmake.exe not found in PATH or Visual Studio installation.' }
        $oldOffline = $env:CARGO_NET_OFFLINE
        try {
            $env:CARGO_NET_OFFLINE = 'true'
            & $cmakeExe -S . -B build-win-release -A x64 -DVOICETYPE_FIXTURE=OFF "-DCMAKE_PREFIX_PATH=$QtPrefix"
            if ($LASTEXITCODE -ne 0) { throw "cmake configure failed ($LASTEXITCODE)" }
            & $cmakeExe --build build-win-release --config Release --target voicetype-win
            if ($LASTEXITCODE -ne 0) { throw "cmake build failed ($LASTEXITCODE)" }
        } finally {
            $env:CARGO_NET_OFFLINE = $oldOffline
        }
    }

    $srcExe = (Resolve-Path 'build-win-release\Release\voicetype-win.exe').Path
    $image = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($srcExe))
    if ($image.Contains('VT_OFFLINE_FIXTURE')) {
        throw 'Refusing to package fixture binary containing VT_OFFLINE_FIXTURE'
    }
    if (-not $image.Contains('PerMonitorV2')) {
        throw 'Release binary is missing embedded PerMonitorV2 DPI manifest'
    }

    Write-Host '== 2. Stage portable directory via windeployqt6 =='
    $stageDir = Join-Path $repoRoot 'build-win-release\stage'
    if (Test-Path $stageDir) { Remove-Item $stageDir -Recurse -Force }
    New-Item -ItemType Directory -Path $stageDir -Force | Out-Null
    $exeDest = Join-Path $stageDir 'voicetype-win.exe'
    Copy-Item -Path $srcExe -Destination $exeDest -Force

    & $deploy `
        --release `
        --compiler-runtime `
        --no-translations `
        --no-opengl-sw `
        --no-system-d3d-compiler `
        --dir $stageDir `
        $exeDest
    if ($LASTEXITCODE -ne 0) { throw "windeployqt6 failed ($LASTEXITCODE)" }

    Get-ChildItem $stageDir -Filter 'vc_redist*.exe' -ErrorAction SilentlyContinue |
        Remove-Item -Force -ErrorAction SilentlyContinue

    $crtDir = Find-MsvcCrtDir $vsInstall
    if ($crtDir) {
        Copy-Item (Join-Path $crtDir '*.dll') $stageDir -Force
    }
    foreach ($crtDll in @('vcruntime140.dll', 'msvcp140.dll')) {
        if (-not (Test-Path (Join-Path $stageDir $crtDll))) {
            throw "Missing required MSVC CRT runtime DLL in stage directory: $crtDll"
        }
    }

    Invoke-SignFile $exeDest

    Write-Host '== 3. Package portable .zip and Inno Setup installer =='
    $distDir = Join-Path $repoRoot 'dist'
    New-Item -ItemType Directory -Path $distDir -Force | Out-Null
    $portableZip = Join-Path $distDir "voicetype-v$Version-win64-portable.zip"
    if (Test-Path $portableZip) { Remove-Item $portableZip -Force }
    Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $portableZip -CompressionLevel Optimal

    if (-not $IsccPath) {
        $candidates = @(
            'D:\Tools\InnoSetup6\ISCC.exe',
            (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'),
            'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
        )
        $IsccPath = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    }

    $artifacts = @($portableZip)
    if ($IsccPath -and (Test-Path $IsccPath)) {
        Write-Host "Building Inno Setup installer with $IsccPath ..."
        $issFile = Join-Path $repoRoot 'windows\packaging\installer.iss'
        & $IsccPath "/DAppVersion=$Version" "/DStageDir=$stageDir" "/DOutputDir=$distDir" $issFile
        if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }
        $setupExe = Join-Path $distDir "voicetype-v$Version-win64-setup.exe"
        if (-not (Test-Path $setupExe)) { throw "Expected installer not found: $setupExe" }
        Invoke-SignFile $setupExe
        $artifacts += $setupExe
    } elseif ($AllowSkipInstaller) {
        Write-Warning 'ISCC.exe not found; skipped Setup .exe build (portable .zip created).'
    } else {
        throw 'ISCC.exe not found; install Inno Setup 6 or pass -IsccPath (or -AllowSkipInstaller).'
    }

    Write-Host '== 4. Generate SHA256SUMS.txt =='
    $sumLines = foreach ($file in $artifacts) {
        $hash = (Get-FileHash -Path $file -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $(Split-Path $file -Leaf)"
    }
    Set-Content -Path (Join-Path $distDir 'SHA256SUMS.txt') -Value $sumLines -Encoding ASCII

    Write-Host "=== Release artifacts ready in $distDir ==="
    Get-ChildItem $distDir | Select-Object Name, @{N='SizeMB';E={[math]::Round($_.Length/1MB,2)}} | Format-Table -AutoSize
} finally {
    Pop-Location
}
