#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#include <QCheckBox>
#include <QComboBox>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSettings>
#include <QString>
#include <QWidget>
#ifndef Q_OS_WIN
#include "config/fcitx_ini.h"
#endif
#include "updater/updater.h"
namespace vt {
class GeneralPage final : public QWidget {
  Q_OBJECT
public:
  GeneralPage(QSettings &prefs, bool unified);
  void load(const VoiceConfig &source);
  bool collect(QJsonObject &doc, QString &error) const;
  QStringList hotwords() const;
#ifndef Q_OS_WIN
  void loadIni(const FcitxValues &values, bool unified);
  void collectIni(FcitxValues &values) const;
#endif
signals:
  void exportRequested(const QString &path);
  void importRequested(const QString &path);

private:
  QSettings &settings;
  vt::UpdateManager updater;
  QLineEdit *hotkeyEdit = nullptr;
#ifdef Q_OS_WIN
  QComboBox *audioDevices = nullptr;
  QComboBox *injectionMode = nullptr;
  QComboBox *previewPosition = nullptr;
  QCheckBox *preRoll = nullptr;
#else
  QLineEdit *audioDeviceEdit = nullptr;
#endif
  QPlainTextEdit *hotwordsEdit = nullptr;
  QLineEdit *contextEdit = nullptr;
};
} // namespace vt
