#include "config/secure_io.h"
#include "config/voice_config.h"
#include <QDir>
#include <QSaveFile>
#include <QScopeGuard>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

std::optional<QByteArray> readRegularFile(const QString &path, bool &exists) {
  QFile file(path);
  const QFileInfo info(file);
  if (info.isSymLink()) {
    exists = true;
    return std::nullopt;
  }
  if (!info.exists()) {
    exists = false;
    return QByteArray{};
  }
  exists = true;
  if (!info.isFile() || !file.open(QIODevice::ReadOnly))
    return std::nullopt;
  const auto bytes = file.readAll();
  if (file.error() != QFile::NoError)
    return std::nullopt;
  return bytes;
}

bool writeOwnerOnlyFile(const QString &path, const QByteArray &data,
                        QString &error) {
  const QFileInfo info(path);
  if (info.isSymLink()) {
    error = QString("拒绝写入符号链接：%1").arg(info.fileName());
    return false;
  }
  if (!QDir().mkpath(info.absolutePath())) {
    error = QString("无法创建目录：%1").arg(info.absolutePath());
    return false;
  }
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) ||
      !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
      file.write(data) != data.size() || !file.commit()) {
    error = QString("无法写入 %1，请检查目录和权限").arg(info.fileName());
    return false;
  }
  return true;
}

static QByteArray readOwnedFile(const QString &path, bool &exists,
                                QString &error, bool ownerOnly) {
  exists = false;
  error.clear();
  const auto name = QFile::encodeName(path);
  const auto parent = QFile::encodeName(QFileInfo(path).absolutePath());
  struct stat st{};
  error = "无法安全读取配置，请检查目录、符号链接及文件所有者";
  if (::lstat(parent.constData(), &st) != 0) {
    if (errno == ENOENT)
      error.clear();
    return {};
  }
  if (!S_ISDIR(st.st_mode))
    return {};
  const int fd =
      ::open(name.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) {
    if (errno == ENOENT)
      error.clear();
    return {};
  }
  const auto cleanup = qScopeGuard([fd] { ::close(fd); });
  QFile file;
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_uid != ::geteuid() || !file.open(fd, QIODevice::ReadOnly))
    return {};
  if (ownerOnly && (st.st_mode & 0777) != 0600) {
    error = "私有配置文件权限必须为 0600";
    return {};
  }
  const auto data = file.readAll();
  if (file.error() != QFile::NoError)
    return {};
  error.clear();
  exists = true;
  return data;
}

QByteArray readOwnerOnlyFile(const QString &path, bool &exists,
                             QString &error) {
  return readOwnedFile(path, exists, error, true);
}

QByteArray readOwnedRegularFile(const QString &path, bool &exists,
                                QString &error) {
  return readOwnedFile(path, exists, error, false);
}

QJsonObject readConfigFile(const QString &path, QString &error) {
  bool exists;
  auto data = readOwnerOnlyFile(path, exists, error);
  return exists ? parseConfig(data, error) : QJsonObject{};
}

bool ensureConflictDirectory(const QString &path, QString &error) {
  auto name = QFile::encodeName(path);
  struct stat st{};
  if ((::mkdir(name.constData(), 0700) == 0 || errno == EEXIST) &&
      ::lstat(name.constData(), &st) == 0 && S_ISDIR(st.st_mode) &&
      st.st_uid == ::geteuid() && (st.st_mode & 0777) == 0700)
    return true;
  error = "冲突目录不安全，请检查目录权限 (0700)";
  return false;
}
