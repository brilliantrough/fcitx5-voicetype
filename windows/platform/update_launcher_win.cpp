#include "updater/update_launcher.h"
#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QSaveFile>
namespace vt {
QString launchWindowsUpdate(const QString &downloadedFilePath,
                            const QString &safeName) {
  if (safeName.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
    const QStringList args = {QStringLiteral("/SILENT"),
                              QStringLiteral("/CLOSEAPPLICATIONS"),
                              QStringLiteral("/RESTARTAPPLICATIONS")};
    if (!QProcess::startDetached(downloadedFilePath, args)) {
      return QStringLiteral("无法启动安装程序，请点击「打开发布页」手动安装。");
    }
    return {};
  }

  // Portable .zip fallback: static UTF-8 BOM script taking all paths as
  // explicit parameters with -LiteralPath to prevent glob/command injection.
  const QString appDir =
      QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
  const QString exePath =
      QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
  const QString zipPath = QDir::toNativeSeparators(downloadedFilePath);
  const QString workDir = QFileInfo(downloadedFilePath).absolutePath();
  const QString scriptPath =
      QDir::toNativeSeparators(workDir + QStringLiteral("/apply_update.ps1"));
  const qint64 pid = QCoreApplication::applicationPid();

  static const char *kUpdaterPs1 =
      "param(\r\n"
      "    [int]$PidToWait,\r\n"
      "    [string]$ZipPath,\r\n"
      "    [string]$AppDir,\r\n"
      "    [string]$ExePath\r\n"
      ")\r\n"
      "$ErrorActionPreference = 'Stop'\r\n"
      "for ($i = 0; $i -lt 60; $i++) {\r\n"
      "    if (-not (Get-Process -Id $PidToWait -ErrorAction "
      "SilentlyContinue)) { break }\r\n"
      "    Start-Sleep -Milliseconds 250\r\n"
      "}\r\n"
      "$stage = Join-Path $env:TEMP ('vt_stage_' + "
      "[guid]::NewGuid().ToString('N'))\r\n"
      "Expand-Archive -LiteralPath $ZipPath -DestinationPath $stage -Force\r\n"
      "$inner = Get-ChildItem -LiteralPath $stage -Force\r\n"
      "$src = if ($inner.Count -eq 1 -and $inner[0].PSIsContainer) { "
      "$inner[0].FullName } else { $stage }\r\n"
      "Get-ChildItem -LiteralPath $src -Force | ForEach-Object {\r\n"
      "    Copy-Item -LiteralPath $_.FullName -Destination $AppDir -Recurse "
      "-Force\r\n"
      "}\r\n"
      "Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction "
      "SilentlyContinue\r\n"
      "Remove-Item -LiteralPath $ZipPath -Force -ErrorAction "
      "SilentlyContinue\r\n"
      "Start-Process -FilePath $ExePath -WorkingDirectory $AppDir\r\n"
      "Remove-Item -LiteralPath $MyInvocation.MyCommand.Path -Force "
      "-ErrorAction SilentlyContinue\r\n";

  QByteArray scriptBytes("\xEF\xBB\xBF", 3);
  scriptBytes.append(kUpdaterPs1);

  QSaveFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly) ||
      sf.write(scriptBytes) != scriptBytes.size() || !sf.commit()) {
    return QStringLiteral("无法生成便携版更新脚本，请手动解压覆盖。");
  }

  const QStringList args = {QStringLiteral("-NoProfile"),
                            QStringLiteral("-ExecutionPolicy"),
                            QStringLiteral("Bypass"),
                            QStringLiteral("-WindowStyle"),
                            QStringLiteral("Hidden"),
                            QStringLiteral("-File"),
                            scriptPath,
                            QStringLiteral("-PidToWait"),
                            QString::number(pid),
                            QStringLiteral("-ZipPath"),
                            zipPath,
                            QStringLiteral("-AppDir"),
                            appDir,
                            QStringLiteral("-ExePath"),
                            exePath};
  if (!QProcess::startDetached(QStringLiteral("powershell.exe"), args)) {
    return QStringLiteral("无法启动便携版更新进程，请手动解压覆盖。");
  }
  return {};
}
} // namespace vt
