#pragma once
#include <QJsonObject>
#include <QSettings>

// An empty snapshot means absence, never a broken or inaccessible file.
struct VoiceConfig {
  explicit VoiceConfig(const QString &dir);
  QString path;
  QString error;
  QJsonObject root;
  bool unified() const;
  bool save(const QJsonObject &next, QString &failure);
  QString skin(const QSettings &settings) const;
  QString theme(const QSettings &settings) const;
  bool setUi(QSettings &settings, const QString &key, const QString &value,
             QString &failure);
  static bool validPreviewPosition(const QString &mode);
};

QString skinName(const QString &id);
QJsonObject parseConfig(const QByteArray &data, QString &error);
