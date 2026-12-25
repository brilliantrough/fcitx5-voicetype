# Install voicetype-win.exe to %LOCALAPPDATA%\Programs\VoiceType, create shortcuts,
# preserve %LOCALAPPDATA%\VoiceType\config.json, and launch in interactive Session 1.
param(
    [string]$QtPrefix = 'D:\Qt\6.12.0\msvc2022_64',
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\VoiceType'),
    [switch]$NoLaunch,
    [switch]$NoDesktopShortcut
)
$ErrorActionPreference = 'Stop'

Push-Location (Join-Path $PSScriptRoot '..')
try {
    $srcExe = Resolve-Path 'build-win-release\Release\voicetype-win.exe'
    $image = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($srcExe.Path))
    if ($image.Contains('VT_OFFLINE_FIXTURE')) {
        throw 'Refusing to install fixture binary containing VT_OFFLINE_FIXTURE'
    }

    $running = Get-Process -Name 'voicetype-win' -ErrorAction SilentlyContinue
    if ($running) {
        Write-Host "Stopping existing voicetype-win ($($running.Id -join ', '))..."
        $running | Stop-Process -Force
        $deadline = (Get-Date).AddSeconds(5)
        while ((Get-Process -Name 'voicetype-win' -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 100
        }
        if (Get-Process -Name 'voicetype-win' -ErrorAction SilentlyContinue) {
            throw 'Existing voicetype-win process did not exit within 5 seconds'
        }
    }

    New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
    $dstExe = Join-Path $InstallDir 'voicetype-win.exe'
    Copy-Item -Path $srcExe.Path -Destination $dstExe -Force

    $deploy = Join-Path $QtPrefix 'bin\windeployqt6.exe'
    if (-not (Test-Path $deploy)) {
        throw "Missing windeployqt6.exe at $deploy"
    }
    & $deploy --release --compiler-runtime --no-translations --no-opengl-sw --no-system-d3d-compiler $dstExe
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt6 failed ($LASTEXITCODE)"
    }
    Get-ChildItem $InstallDir -Filter 'vc_redist*.exe' -ErrorAction SilentlyContinue |
        Remove-Item -Force -ErrorAction SilentlyContinue
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsInstall) {
            $crtDir = Get-ChildItem "$vsInstall\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory -ErrorAction SilentlyContinue |
                Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
            if ($crtDir) {
                Copy-Item (Join-Path $crtDir '*.dll') $InstallDir -Force
            }
        }
    }

    $wsh = New-Object -ComObject WScript.Shell
    $startMenu = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\VoiceType.lnk'
    $sc = $wsh.CreateShortcut($startMenu)
    $sc.TargetPath = $dstExe
    $sc.WorkingDirectory = $InstallDir
    $sc.Description = 'VoiceType Windows 语音听写伴随悬浮条'
    $sc.Save()

    if (-not $NoDesktopShortcut) {
        $desktopLink = Join-Path ([Environment]::GetFolderPath('Desktop')) 'VoiceType.lnk'
        $dsc = $wsh.CreateShortcut($desktopLink)
        $dsc.TargetPath = $dstExe
        $dsc.WorkingDirectory = $InstallDir
        $dsc.Description = 'VoiceType Windows 语音听写伴随悬浮条'
        $dsc.Save()
    }

    $srcHash = (Get-FileHash -Algorithm SHA256 -Path $srcExe.Path).Hash
    $dstHash = (Get-FileHash -Algorithm SHA256 -Path $dstExe).Hash
    if ($srcHash -ne $dstHash) {
        throw 'Installed binary hash mismatch'
    }
    Write-Host "INSTALLED: $dstExe (SHA256=$dstHash)"

    if (-not $NoLaunch) {
        $curSession = (Get-Process -Id $PID).SessionId
        if ($curSession -eq 0) {
            throw 'Cannot launch GUI in Session 0; run install-win.ps1 from interactive Session 1 or pass -NoLaunch'
        }
        $proc = Start-Process -FilePath $dstExe -WorkingDirectory $InstallDir -PassThru
        Start-Sleep -Milliseconds 1200
        $live = Get-Process -Id $proc.Id -ErrorAction SilentlyContinue
        if (-not $live -or $live.HasExited) {
            throw "voicetype-win.exe exited unexpectedly right after launch (PID=$($proc.Id))"
        }
        Write-Host "LAUNCHED: PID=$($live.Id) SessionId=$($live.SessionId) Path=$($live.Path)"
    }
} finally {
    Pop-Location
}
