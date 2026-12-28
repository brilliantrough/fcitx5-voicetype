#include "config/secure_io.h"
#include "config/voice_config.h"
#include "win_secfile.h"
#include <QDir>
#include <windows.h>
std::optional<QByteArray> readRegularFile(const QString &path, bool &exists) {
  QString error;
  auto bytes = readOwnerOnlyFile(path, exists, error);
  if (error.isEmpty())
    return bytes;
  exists = true;
  return std::nullopt;
}

bool writeOwnerOnlyFile(const QString &path, const QByteArray &data,
                        QString &error) {
  std::string reason;
  if (!vt::writePrivateFileAtomic(QDir::toNativeSeparators(path).toStdWString(),
                                  data.toStdString(), reason)) {
    error = QString::fromStdString(reason);
    return false;
  }
  return true;
}

QByteArray readOwnerOnlyFile(const QString &path, bool &exists,
                             QString &error) {
  exists = false;
  error.clear();
  const auto file = QDir::toNativeSeparators(path).toStdWString();
  std::string bytes, reason;
  if (!vt::readPrivateFile(file, bytes, reason)) {
    if (!vt::hasReparsePoint(file) &&
        GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES &&
        (GetLastError() == ERROR_FILE_NOT_FOUND ||
         GetLastError() == ERROR_PATH_NOT_FOUND))
      return {};
    error = QString::fromStdString(reason);
    return {};
  }
  exists = true;
  return QByteArray::fromStdString(bytes);
}
QJsonObject readConfigFile(const QString &path, QString &error) {
  bool exists;
  auto data = readOwnerOnlyFile(path, exists, error);
  return exists ? parseConfig(data, error) : QJsonObject{};
}

bool ensureConflictDirectory(const QString &path, QString &error) {
  std::string reason;
  if (vt::ensureConflictDirectory(QDir::toNativeSeparators(path).toStdWString(),
                                  reason))
    return true;
  error = QString::fromStdString(reason);
  return false;
}
