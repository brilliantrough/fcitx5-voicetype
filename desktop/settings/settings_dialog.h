#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QList>
#include "updater/updater.h"
#ifdef Q_OS_WIN
#include "windows/win_hotkey.h"
#endif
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
#ifdef Q_OS_WIN
  static std::optional<vt::Hotkey> hotkey(QString text);
  static bool validPreviewPosition(const QString &mode);
#endif
};

struct RecentComparison {
  static RecentComparison fromDelivery(const QString &raw, const QString &text,
                                       const QString &reason, quint64 ms);
  QString summary;
  QString raw;
  QString committed;
};

struct QuickProfileItem {
  QString id;
  QString name;
  QString protocol;
  QString model;
  bool configured = false;
  bool active = false;
};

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

  // Shared helpers for the floating bar quick menu & automated tests.
  static QString normalizePolishEndpoint(const QString &protocol,
                                         const QString &baseUrl);
  static QString quickMenuStyle(const VoiceConfig &config,
                                const QSettings &settings);
  static std::optional<bool> readPolishEnabled(const QString &dir);
  static bool togglePolishEnabled(const QString &dir, bool enabled,
                                  QString &error);
  static QList<QuickProfileItem>
      readQuickProfiles(const QString &voiceConfigDir);
  static bool switchActivePolishProfile(const QString &voiceConfigDir,
                                        const QString &profileId,
                                        QString &error);
  static std::optional<bool> readWordBookEnabled(const QString &voiceConfigDir);
  static bool toggleWordBookEnabled(const QString &voiceConfigDir, bool enabled,
                                    QString &error);

signals:
  void settingsApplied();
  void skinChanged();
  void comparisonCleared();

private:
  struct IniEntry {
    QString key;
    QString value;
  };
  struct IniSection {
    QString name;
    QList<IniEntry> entries;
  };
  struct PolishProfile {
    QString id;
    QString name;
    QString protocol = QStringLiteral("volc_ark");
    QString baseUrl;
    QString apiKey;
    QString model;
    QString thinking = QStringLiteral("disabled");
    int thinkingBudget = 1024;
    QString reasoningEffort = QStringLiteral("default");
    int maxTokens = 0;
    int timeoutBaseSec = 5;
    int timeoutMaxSec = 30;
    QString systemPrompt;
  };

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
  void notifyFcitxReload();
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

  std::optional<QByteArray> readRegularFile(const QString &path,
                                            bool &exists) const;
  bool writeSecureFile(const QString &path, const QByteArray &data,
                       QString &error) const;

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
  QList<IniSection> loadedIni;
  bool iniReadable = true;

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
