#pragma once
#include <QJsonObject>

namespace SyncModel {
#ifdef Q_OS_WIN
inline constexpr auto platform = "windows";
#else
inline constexpr auto platform = "linux";
#endif
QJsonObject project(const QJsonObject &root);
bool valid(const QJsonObject &payload);
QJsonObject apply(QJsonObject root, const QJsonObject &payload);
QJsonObject merge(const QJsonObject &base, const QJsonObject &local,
                  const QJsonObject &remote, bool newer, bool &conflict);
QString conflictName(const QByteArray &bytes, const QString &updated);
} // namespace SyncModel
