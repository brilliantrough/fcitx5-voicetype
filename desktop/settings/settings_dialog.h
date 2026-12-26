#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#ifndef Q_OS_WIN
#include "config/fcitx_ini.h"
#endif
#include "updater/updater.h"
#include <QDialog>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <optional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QWidget;
class Transcript;

class SettingsDialog : public QDialog {
  Q_OBJECT
public:
  enum Page {
    GeneralPage = 0,
    AsrPage = 1,
    PolishPage = 2,
    WordBookPage = 3,
    ComparePage = 4,
    AppearancePage = 5,
  };

  SettingsDialog(QSettings &barSettings, const QString &voiceConfigDir,
                 const QString &fcitxConfigPath, bool pluginOnline,
                 const RecentComparison &recent = {},
                 QWidget *parent = nullptr);

  void selectPage(Page page, const QString &pickedWrongWord = {});
  void setRecentComparison(const RecentComparison &recent);
  bool saveAll();
  bool exportConfig(const QString &path, QString &error);
  bool importConfig(const QString &path, QString &error);

  static QString quickMenuStyle(const VoiceConfig &config,
                                const QSettings &settings);

signals:
  void settingsApplied();
  void skinChanged();
  void comparisonCleared();

private:
  void buildUi();
  QWidget *buildSidebar();
  QWidget *buildGeneralPage();
  QWidget *buildAsrPage();
  QWidget *buildPolishPage();
  QWidget *buildWordBookPage();
  QWidget *buildComparePage();
  QWidget *buildAppearancePage();

  QFrame *makeCard(const QString &title = {}, const QString &subtitle = {});
  QWidget *makeSecretInput(QLineEdit *&edit, const QString &placeholder);

  void applyTheme(const QString &mode);
  bool resolvedDark(const QString &mode) const;
  void loadAll();
#ifndef Q_OS_WIN
  void loadFcitxIni();
  bool saveFcitxIni(QString &error);
#endif
  void loadAsrJson();
  void loadPolishJson();
  void loadWordBookJson();
  void reloadSkins();

  bool collectConfig(QJsonObject &doc, QString &error);
  bool saveAsrJson(QString &error, QJsonObject *config = nullptr);
  bool savePolishJson(QString &error, QJsonObject *config = nullptr);
  bool saveWordBookJson(QString &error, QJsonObject *config = nullptr);
  void applied();

  void updateAsrUi(const QString &provider);
  void updatePolishUi(bool rebuildThinking);
  void syncEditorToProfile();
  void loadProfileToEditor(int index);
  void refreshPolishProfileList();
  void updatePolishActiveBanner();
  void addPolishProfile();
  void removeCurrentPolishProfile();
  void testPolishConnection();
  void addWordRow(const QString &wrong, const QString &right);
  void filterWordTable(const QString &query);
  void setFeedback(const QString &text, const QString &kind = {});

  QSettings &settings;
  QString configDir;
  VoiceConfig source;
  QString fcitxPath;
  bool online = false;
  QString themeMode = QStringLiteral("auto");

  // Sidebar & header
  QListWidget *navList = nullptr;
  QStackedWidget *pageStack = nullptr;
  QLabel *pageTitle = nullptr;
  QLabel *pageSubtitle = nullptr;
  QLabel *feedbackLabel = nullptr;
  QButtonGroup *themeGroup = nullptr;
  QPushButton *saveButton = nullptr;

  // General page (voicetype.conf)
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
#ifndef Q_OS_WIN
  QList<IniSection> loadedIni;
  bool iniReadable = true;
#endif

  // ASR page (volc keys in voicetype.conf + presets in asr.json)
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

  // Polish page (ark.json multi-profile + polish.enabled)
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
  QLabel *polishEndpointHint = nullptr;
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
  QPlainTextEdit *polishPromptEdit = nullptr;
  QPushButton *testPolishBtn = nullptr;
  QLabel *testPolishStatus = nullptr;
  QNetworkAccessManager network;
  QList<PolishProfile> polishProfiles;
  QString activeProfileId = QStringLiteral("volc_ark");
  int editingProfileIdx = -1;
  bool loadingProfileUi = false;
  bool polishReadable = true;

  // WordBook page (corrections.json)
  QCheckBox *wordBookEnabledCheck = nullptr;
  QLineEdit *wordSearchEdit = nullptr;
  QTableWidget *wordTable = nullptr;
  std::optional<QByteArray> loadedWordBook;
  bool wordBookReadable = true;
  bool wordBookDirty = false;

  // Compare page (in-memory recent transcript only)
  RecentComparison recentCompare;
  QLabel *compareSummaryLabel = nullptr;
  Transcript *compareBefore = nullptr;
  QPlainTextEdit *compareAfter = nullptr;
  QPushButton *compareClearBtn = nullptr;

  // Appearance page
  QListWidget *skinList = nullptr;
  QLabel *skinHint = nullptr;
  vt::UpdateManager updater;
};
