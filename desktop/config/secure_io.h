#pragma once
#include <QJsonObject>
#include <optional>

QByteArray readOwnerOnlyFile(const QString &path, bool &exists, QString &error);
#ifndef Q_OS_WIN
QByteArray readOwnedRegularFile(const QString &path, bool &exists,
                                QString &error);
#endif
bool ensureConflictDirectory(const QString &path, QString &error);
QJsonObject readConfigFile(const QString &path, QString &error);
bool writeConfigFile(const QString &path, const QJsonObject &doc,
                     QString &error);
std::optional<QByteArray> readRegularFile(const QString &path, bool &exists);
std::optional<QJsonObject> readRegularJsonObject(const QString &path,
                                                 bool &exists);
bool writeOwnerOnlyFile(const QString &path, const QByteArray &bytes,
                        QString &error);
