#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QString>
#include <QWidget>

namespace vt {
class PolishPage final : public QWidget {
  Q_OBJECT
public:
  PolishPage(const VoiceConfig &config, const QString &dir);
  void loadPolishJson();
  bool savePolishJson(QString &error, QJsonObject *config = nullptr);
  QList<PolishProfile> currentProfiles();
  QString currentActiveProfileId() const { return activeProfileId; }

signals:
  void feedback(const QString &text, const QString &kind);
  void invalidInput();

private:
  const VoiceConfig &source;
  QString configDir;
  QCheckBox *polishEnabledCheck = nullptr;
  QListWidget *polishProfileList = nullptr;
  QPushButton *addProfileBtn = nullptr;
  QPushButton *delProfileBtn = nullptr;
  QLabel *polishActiveBadge = nullptr;
  QLabel *polishActiveHint = nullptr;
  QPushButton *setActiveProfileBtn = nullptr;
  QLineEdit *polishNameEdit = nullptr;
  QComboBox *polishProtoCombo = nullptr;
  QLineEdit *polishBaseUrlEdit = nullptr;
  QLineEdit *polishApiKeyEdit = nullptr;
  QPushButton *polishKeyToggleBtn = nullptr;
  QLineEdit *polishModelEdit = nullptr;
  QComboBox *polishThinkingCombo = nullptr;
  QFormLayout *reasonForm = nullptr;
  QWidget *effortRow = nullptr;
  QComboBox *polishEffortCombo = nullptr;
  QWidget *budgetRow = nullptr;
  QSpinBox *polishBudgetSpin = nullptr;
  QSpinBox *polishMaxTokensSpin = nullptr;
  QSpinBox *polishTimeoutBaseSpin = nullptr;
  QSpinBox *polishTimeoutMaxSpin = nullptr;
  QCheckBox *polishAutoRetryCheck = nullptr;
  QPlainTextEdit *polishPromptEdit = nullptr;
  QPushButton *testPolishBtn = nullptr;
  QLabel *testPolishStatus = nullptr;
  QNetworkAccessManager network;
  QList<PolishProfile> polishProfiles;
  QString activeProfileId = QStringLiteral("volc_ark");

  int editingProfileIdx = -1;
  bool loadingProfileUi = false;
  bool polishReadable = true;

  void updatePolishUi(bool rebuildThinking);
  void syncEditorToProfile();
  void loadProfileToEditor(int index);
  void refreshPolishProfileList();
  void updatePolishActiveBanner();
  void addPolishProfile();
  void removeCurrentPolishProfile();
#ifndef VOICETYPE_FIXTURE
  void testPolishConnection();
#endif
};
} // namespace vt
