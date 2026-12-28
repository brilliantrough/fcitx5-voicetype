# Requires x64 MSVC, Rust MSVC, CMake, Qt6 Widgets/Network and Python with websockets.sync.
param([string]$QtPrefix = 'D:\Qt\6.12.0\msvc2022_64')
$ErrorActionPreference = 'Stop'
function Run([string]$program, [string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program failed ($LASTEXITCODE)" }
}

# Read RT_MANIFEST #1 as data. A raw string scan may find unrelated Qt resources.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ManifestResource {
    [DllImport("kernel32", CharSet=CharSet.Unicode)] static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
    [DllImport("kernel32")] static extern IntPtr FindResource(IntPtr module, IntPtr name, IntPtr type);
    [DllImport("kernel32")] static extern IntPtr LoadResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32")] static extern IntPtr LockResource(IntPtr data);
    [DllImport("kernel32")] static extern uint SizeofResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32")] static extern bool FreeLibrary(IntPtr module);
    public static byte[] Read(string path) {
        IntPtr module = LoadLibraryEx(path, IntPtr.Zero, 2);
        if (module == IntPtr.Zero) throw new Exception("Cannot load " + path);
        try {
            IntPtr resource = FindResource(module, (IntPtr)1, (IntPtr)24);
            if (resource == IntPtr.Zero) throw new Exception("Missing RT_MANIFEST #1: " + path);
            byte[] bytes = new byte[SizeofResource(module, resource)];
            Marshal.Copy(LockResource(LoadResource(module, resource)), bytes, 0, bytes.Length);
            return bytes;
        } finally { FreeLibrary(module); }
    }
}
'@

Push-Location (Join-Path $PSScriptRoot '..')
$previous = $env:CARGO_NET_OFFLINE
$oldPath = $env:PATH
$oldPlatform = $env:QT_QPA_PLATFORM
try {
    $env:CARGO_NET_OFFLINE = 'true'
    $env:PATH = (Join-Path $QtPrefix 'bin') + ';' + $oldPath
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path $vswhere) {
            $vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
            if ($vsInstall) {
                $vsCmake = Join-Path $vsInstall 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
                if (Test-Path $vsCmake) { $env:PATH = "$vsCmake;$env:PATH" }
            }
        }
    }
    $prefix = "-DCMAKE_PREFIX_PATH=$QtPrefix"
    Run python @('-I', 'scripts/checks/check_assets.py', '--self-test')
    Run python @('-I', 'scripts/checks/check_architecture.py', '--self-test')
    Run cargo @('fmt', '--all', '--', '--check')
    Run cargo @('clippy', '--locked', '--all-targets', '--', '-D', 'warnings')
    Run cargo @('test', '--locked')
    Run cmake @('-S', '.', '-B', 'build-win-fixture', '-A', 'x64', '-DVOICETYPE_FIXTURE=ON', $prefix)
    Run cmake @('--build', 'build-win-fixture', '--config', 'Release', '--target', 'check-win-session', 'test_skins', 'test_webdav_sync', 'test_updater', 'test_settings_unified', 'test_win_preview', 'voicetype-win-fixture')
    Run python @('-B', '-O', 'tests/windows/check_win_core.py', 'build-win-fixture/Release/check-win-session.exe')
    $env:QT_QPA_PLATFORM = 'offscreen'
    foreach ($test in 'test_skins', 'test_webdav_sync', 'test_updater', 'test_settings_unified', 'test_win_preview') {
        Run ".\build-win-fixture\Release\$test.exe" @()
    }
    Run cmake @('-S', '.', '-B', 'build-win-release', '-A', 'x64', '-DVOICETYPE_FIXTURE=OFF', $prefix)
    Run cmake @('--build', 'build-win-release', '--config', 'Release', '--target', 'voicetype-win')
    $version = (Select-String -Path Cargo.toml -Pattern '^version = "([0-9.]+)"').Matches[0].Groups[1].Value
    foreach ($variant in 'fixture', 'release') {
        $app = if ($variant -eq 'fixture') { 'voicetype-win-fixture' } else { 'voicetype-win' }
        $exe = Resolve-Path "build-win-$variant/Release/$app.exe"
        $image = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe.Path))
        if ($image.Contains('VT_OFFLINE_FIXTURE') -ne ($variant -eq 'fixture')) {
            throw "Unexpected VT_OFFLINE_FIXTURE marker in $app.exe"
        }
        $manifest = [xml]::new()
        $manifest.Load([IO.MemoryStream]::new([ManifestResource]::Read($exe.Path)))
        if ($manifest.assembly.assemblyIdentity.version -ne "$version.0" -or
            $manifest.SelectSingleNode("//*[local-name()='dpiAwareness']").InnerText -ne 'PerMonitorV2' -or
            $manifest.assembly.trustInfo.security.requestedPrivileges.requestedExecutionLevel.level -ne 'asInvoker') {
            throw "Wrong RT_MANIFEST #1 version, DPI or execution level in $app.exe"
        }
    }
    Write-Host 'PASS: Windows offline gate (no live microphone, desktop injection or paid calls)'
} finally {
    $env:CARGO_NET_OFFLINE = $previous
    $env:PATH = $oldPath
    $env:QT_QPA_PLATFORM = $oldPlatform
    Pop-Location
}
