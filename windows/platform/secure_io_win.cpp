#include "config/secure_io.h"
#include "config/voice_config.h"
#include "win_secfile.h"
#include <QDir>
#include <QJsonDocument>
#include <windows.h>
std::optional<QByteArray> readRegularFile(const QString &path, bool &exists) {
  const auto file = QDir::toNativeSeparators(path).toStdWString();
  exists = true;
  std::string bytes, reason;
  if (vt::readPrivateFile(file, bytes, reason))
    return QByteArray::fromStdString(bytes);
  if (!vt::hasReparsePoint(file) &&
      GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES &&
      (GetLastError() == ERROR_FILE_NOT_FOUND ||
       GetLastError() == ERROR_PATH_NOT_FOUND)) {
    exists = false;
    return QByteArray{};
  }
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

QJsonObject readConfigFile(const QString &path, QString &error) {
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
  const auto data = QByteArray::fromStdString(bytes);
  return parseConfig(data, error);
}

bool writeConfigFile(const QString &path, const QJsonObject &doc,
                     QString &error) {
  const auto data = QJsonDocument(doc).toJson();
  return writeOwnerOnlyFile(path, data, error);
}
