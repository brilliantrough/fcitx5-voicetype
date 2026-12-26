#include "updater/update_launcher.h"
#include <QDir>
#include <QDirIterator>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
namespace vt {
QString launchLinuxUpdate(const QString &downloadedFilePath,
                          const QString &safeName) {
  const QString workDir = QFileInfo(downloadedFilePath).absolutePath();
  auto fail = [&](const QString &msg) {
    QDir(workDir).removeRecursively();
    return msg;
  };
  if (!safeName.endsWith(QStringLiteral(".tar.gz"), Qt::CaseInsensitive)) {
    return fail(
        QStringLiteral("不支持的 Linux 更新包格式，请点击「打开发布页」。"));
  }
  const QString stageDir = QDir(workDir).filePath(QStringLiteral("stage"));
  if (!QDir().mkpath(stageDir)) {
    return fail(QStringLiteral("无法创建解压目录，请检查权限。"));
  }
  const QStringList tarArgs = {QStringLiteral("--no-same-owner"),
                               QStringLiteral("--no-same-permissions"),
                               QStringLiteral("-xzf"),
                               downloadedFilePath,
                               QStringLiteral("-C"),
                               stageDir};
  if (QProcess::execute(QStringLiteral("tar"), tarArgs) != 0) {
    return fail(QStringLiteral("解压 Linux 更新包失败，已中止更新。"));
  }
  // Reject any symlink inside the extracted archive to block tar-slip/escapes.
  QDirIterator it(stageDir,
                  QDir::AllEntries | QDir::Hidden | QDir::System |
                      QDir::NoDotAndDotDot,
                  QDirIterator::Subdirectories);
  while (it.hasNext()) {
    it.next();
    if (it.fileInfo().isSymLink()) {
      return fail(QStringLiteral("更新包包含非法符号链接，已中止更新。"));
    }
  }
  const QFileInfoList topEntries =
      QDir(stageDir).entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
  const QString srcRoot = (topEntries.size() == 1 && topEntries.first().isDir())
                              ? topEntries.first().absoluteFilePath()
                              : stageDir;
  for (const auto *req : {"libvoicetype.so", "voicetype-bar", "voicetype.conf",
                          "voicetype-bar.service", "install"}) {
    const QFileInfo fi(QDir(srcRoot).filePath(QString::fromLatin1(req)));
    if (fi.isSymLink() || !fi.isFile()) {
      return fail(QStringLiteral("更新包缺少必要文件 %1，已中止更新。")
                      .arg(QString::fromLatin1(req)));
    }
  }

  const QString scriptPath =
      QDir(workDir).filePath(QStringLiteral("apply_update.sh"));
  static const char *kUpdaterSh =
      "#!/bin/sh\n"
      "set -eu\n"
      "SRC=\"$1\"\n"
      "WORKDIR=\"$2\"\n"
      "LOG=\"${XDG_STATE_HOME:-$HOME/.local/state}/voicetype/"
      "last-update.log\"\n"
      "mkdir -p \"$(dirname \"$LOG\")\"\n"
      "trap 'rm -rf \"$WORKDIR\"' EXIT\n"
      "if python3 -I \"$SRC/install\" --from-dir \"$SRC\" -y --gui-elevate "
      ">\"$LOG\" 2>&1; then\n"
      "  command -v notify-send >/dev/null 2>&1 && notify-send \"VoiceType\" "
      "\"已升级到最新版本\" || true\n"
      "else\n"
      "  ERR=$(tail -n 3 \"$LOG\" 2>/dev/null || printf '%s' \"请查看 $LOG\")\n"
      "  command -v notify-send >/dev/null 2>&1 && notify-send -u critical -- "
      "\"VoiceType 更新失败\" \"$ERR\" || true\n"
      "  exit 1\n"
      "fi\n";
  QSaveFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly) || sf.write(kUpdaterSh) <= 0 ||
      !sf.commit()) {
    return fail(QStringLiteral("无法生成 Linux 更新脚本，请检查权限。"));
  }

  // Launch outside voicetype-bar.service's cgroup so restarting the user
  // service during installation does not kill the updater mid-flight.
  const QString systemdRun =
      QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
  bool started = false;
  if (!systemdRun.isEmpty()) {
    started = QProcess::startDetached(
        systemdRun, {QStringLiteral("--user"), QStringLiteral("--scope"),
                     QStringLiteral("--collect"), QStringLiteral("/bin/sh"),
                     scriptPath, srcRoot, workDir});
  } else {
    started = QProcess::startDetached(QStringLiteral("/bin/sh"),
                                      {scriptPath, srcRoot, workDir});
  }
  if (!started) {
    return fail(QStringLiteral("无法启动后台更新进程，请手动升级。"));
  }
  return {};
}
} // namespace vt
