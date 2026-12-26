#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#ifndef Q_OS_WIN
#include "config/fcitx_ini.h"
#endif
#include <QDialog>
class QButtonGroup;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
namespace vt {
class GeneralPage;
class AsrPage;
class PolishPage;
class WordBookPage;
class ComparePage;
class AppearancePage;
} // namespace vt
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
  void buildUi(const RecentComparison &recent);
  QWidget *buildSidebar();
  void loadAll();
#ifndef Q_OS_WIN
  void loadFcitxIni();
  bool saveFcitxIni(QString &error);
#endif
  bool collectConfig(QJsonObject &doc, QString &error);
  void applied();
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

#ifndef Q_OS_WIN
  QList<IniSection> loadedIni;
  bool iniReadable = true;
#endif
  vt::GeneralPage *general;
  vt::AsrPage *asr;
  vt::PolishPage *polish;
  vt::WordBookPage *wordbook;
  vt::ComparePage *compare;
  vt::AppearancePage *appearance;
};
