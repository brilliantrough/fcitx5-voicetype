#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QStackedWidget>
#include <QString>
#include <QWidget>
#ifndef Q_OS_WIN
#include "config/fcitx_ini.h"
#endif
namespace vt {
class AsrPage final : public QWidget {
  Q_OBJECT
public:
  AsrPage(const VoiceConfig &config, const QString &dir);
  void loadAsrJson();
  void load() {
    loadAsrJson();
    updateAsrUi(currentAsrProvider);
  }
  bool saveAsrJson(QString &error, QJsonObject *config = nullptr);

#ifndef Q_OS_WIN
  void loadIni(const FcitxValues &values);
  void collectIni(FcitxValues &values) const;
#endif
signals:
  void feedback(const QString &text, const QString &kind);
  void invalidInput();

private:
  const VoiceConfig &source;
  QString configDir;
  QButtonGroup *asrGroup = nullptr;
  QStackedWidget *asrStack = nullptr;
  QFrame *asrPlannedBanner = nullptr;
  QLabel *asrPlannedText = nullptr;
  QString currentAsrProvider = QStringLiteral("volcengine");
  QLineEdit *volcArkKeyEdit = nullptr;
  QLineEdit *volcSpeechKeyEdit = nullptr;
  QLineEdit *volcPlanUrlEdit = nullptr;
  QLineEdit *volcSpeechUrlEdit = nullptr;
  QLineEdit *volcResV2Edit = nullptr;
  QLineEdit *volcResV1Edit = nullptr;
  QLineEdit *openaiAsrUrlEdit = nullptr;
  QLineEdit *openaiAsrKeyEdit = nullptr;
  QLineEdit *openaiAsrModelEdit = nullptr;
  QLineEdit *openaiAsrLangEdit = nullptr;
  QLineEdit *iflytekUrlEdit = nullptr;
  QLineEdit *iflytekAppIdEdit = nullptr;
  QLineEdit *iflytekKeyEdit = nullptr;
  QLineEdit *iflytekSecretEdit = nullptr;
  QLineEdit *iflytekLangEdit = nullptr;
  QLineEdit *onnxDirEdit = nullptr;
  QComboBox *onnxArchCombo = nullptr;
  QSpinBox *onnxThreadsSpin = nullptr;
  QComboBox *onnxDeviceCombo = nullptr;
  bool asrReadable = true;

  void updateAsrUi(const QString &provider);
};
} // namespace vt
