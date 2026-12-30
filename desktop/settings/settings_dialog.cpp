#include "settings_dialog.h"
#include "appearance_page.h"
#include "asr_page.h"
#include "compare_page.h"
#include "config/secure_io.h"
#include "general_page.h"
#include "platform_hooks.h"
#include "polish_page.h"
#include "settings_theme.h"
#include "sync/sync_model.h"
#include "sync_page.h"
#include "wordbook_page.h"
#include <QJsonArray>
#include <QJsonDocument>
#ifndef Q_OS_WIN
#include <QTemporaryFile>
#include <unistd.h>
#endif
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>
SettingsDialog::SettingsDialog(QSettings &barSettings,
                               const QString &voiceConfigDir,
                               const QString &fcitxConfigPath,
                               bool pluginOnline,
                               const RecentComparison &recent, QWidget *parent)
    : QDialog(parent), settings(barSettings), configDir(voiceConfigDir),
      source(voiceConfigDir), fcitxPath(fcitxConfigPath), online(pluginOnline) {
  if (!configDir.endsWith('/'))
    configDir += '/';
  setWindowTitle("VoiceType 设置");
  resize(920, 650);
  setMinimumSize(780, 560);
  themeMode = source.theme(settings);
  if (themeMode != "light" && themeMode != "dark")
    themeMode = "auto";
  buildUi(recent);
  applyTheme(this, navList, themeMode);
  loadAll();
}

void SettingsDialog::setRecentComparison(const RecentComparison &recent) {
  compare->setRecentComparison(recent);
}
void SettingsDialog::buildUi(const RecentComparison &recent) {
  auto *root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  root->addWidget(buildSidebar());

  auto *right = new QWidget;
  right->setObjectName("workspace");
  auto *rightLayout = new QVBoxLayout(right);
  rightLayout->setContentsMargins(0, 0, 0, 0);
  rightLayout->setSpacing(0);

  // Page header
  auto *header = new QFrame;
  header->setObjectName("pageHeader");
  auto *headerLayout = new QVBoxLayout(header);
  headerLayout->setContentsMargins(28, 16, 28, 14);
  pageTitle = new QLabel;
  pageTitle->setObjectName("pageTitle");
  headerLayout->addWidget(pageTitle);
  rightLayout->addWidget(header);

  // Stacked pages
  pageStack = new QStackedWidget;

  general = new vt::GeneralPage(settings, source.unified());
  asr = new vt::AsrPage(source, configDir);
  polish = new vt::PolishPage(source, configDir);
  wordbook = new vt::WordBookPage(source, configDir);
  compare = new vt::ComparePage(recent, [this] {
    return vt::PolishContext{polish->currentProfiles(),
                             polish->currentActiveProfileId(),
                             general->hotwords(), wordbook->activeHints()};
  });
  appearance = new vt::AppearancePage(configDir);
  cloud = new vt::SyncPage(configDir);
  connect(cloud, &vt::SyncPage::requested, this,
          [this](WebDavSync::Mode mode) { saveAll(mode); });
  connect(general, &vt::GeneralPage::exportRequested, this,
          [this](const QString &path) {
            QString error;
            if (exportConfig(path, error))
              setFeedback("配置已导出", "ok");
            else
              setFeedback(error, "error");
          });
  connect(general, &vt::GeneralPage::importRequested, this,
          [this](const QString &path) {
            QString error;
            if (!importConfig(path, error))
              setFeedback(error, "error");
          });
  connect(asr, &vt::AsrPage::feedback, this, &SettingsDialog::setFeedback);
  connect(asr, &vt::AsrPage::invalidInput, this,
          [this] { selectPage(AsrPage); });
  connect(polish, &vt::PolishPage::feedback, this,
          &SettingsDialog::setFeedback);
  connect(polish, &vt::PolishPage::invalidInput, this,
          [this] { selectPage(PolishPage); });
  connect(wordbook, &vt::WordBookPage::feedback, this,
          &SettingsDialog::setFeedback);
  connect(wordbook, &vt::WordBookPage::invalidInput, this,
          [this] { selectPage(WordBookPage); });
  connect(compare, &vt::ComparePage::pickedWord, this,
          [this](const QString &picked) { selectPage(WordBookPage, picked); });
  connect(compare, &vt::ComparePage::comparisonCleared, this,
          &SettingsDialog::comparisonCleared);
  connect(compare, &vt::ComparePage::comparisonUpdated, this,
          &SettingsDialog::comparisonUpdated);
  connect(compare, &vt::ComparePage::feedback, this,
          &SettingsDialog::setFeedback);
  connect(appearance, &vt::AppearancePage::openRequested, this, [this] {
    QString error;
    if (!prepareSkinDirectory(source, error)) {
      setFeedback(error, "error");
      return;
    }
    const QString themesDir = configDir + "themes";
    QDir().mkpath(themesDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(themesDir));
  });
  connect(appearance, &vt::AppearancePage::skinSelected, this,
          [this](const QString &id) {
            QString error;
            if (!source.setUi(settings, "skin", id, error)) {
              setFeedback(error, "error");
              appearance->reloadSkins(source.skin(settings));
              return;
            }
            emit skinChanged();
          });
  pageStack->addWidget(wrapScrollPage(general));
  pageStack->addWidget(wrapScrollPage(asr));
  pageStack->addWidget(wrapScrollPage(polish));
  pageStack->addWidget(wordbook);
  pageStack->addWidget(compare);
  pageStack->addWidget(wrapScrollPage(appearance));
  pageStack->addWidget(wrapScrollPage(cloud));
  rightLayout->addWidget(pageStack, 1);

  // Sticky footer bar
  auto *footer = new QFrame;
  footer->setObjectName("footerBar");
  auto *footerLayout = new QHBoxLayout(footer);
  footerLayout->setContentsMargins(28, 12, 28, 12);
  footerLayout->setSpacing(10);
  feedbackLabel = new QLabel;
  feedbackLabel->setObjectName("feedbackLabel");
  feedbackLabel->setWordWrap(true);
  footerLayout->addWidget(feedbackLabel, 1);

  auto *closeBtn = new QPushButton("关闭");
  closeBtn->setObjectName("secondaryBtn");
  closeBtn->setCursor(Qt::PointingHandCursor);
  saveButton = new QPushButton("保存");
  saveButton->setObjectName("primaryBtn");
  saveButton->setCursor(Qt::PointingHandCursor);
  footerLayout->addWidget(closeBtn);
  footerLayout->addWidget(saveButton);
  rightLayout->addWidget(footer);

  root->addWidget(right, 1);

  connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
  connect(saveButton, &QPushButton::clicked, this, [this] { saveAll(); });

  connect(navList, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= pageStack->count())
      return;
    pageStack->setCurrentIndex(row);
    pageTitle->setText(navList->item(row)->text());
    if (row == static_cast<int>(ComparePage))
      compare->refreshProfiles();
  });
  navList->setCurrentRow(0);
}

QWidget *SettingsDialog::buildSidebar() {
  auto *rail = new QFrame;
  rail->setObjectName("sidebar");
  rail->setFixedWidth(218);
  auto *layout = new QVBoxLayout(rail);
  layout->setContentsMargins(14, 18, 14, 14);
  layout->setSpacing(14);

  // Brand block
  auto *brandRow = new QHBoxLayout;
  brandRow->setSpacing(10);
  auto *badge = new QLabel;
  badge->setPixmap(makeBrandBadge(devicePixelRatioF()));
  badge->setFixedSize(32, 32);
  auto *brandText = new QVBoxLayout;
  brandText->setSpacing(1);
  auto *name = new QLabel("VoiceType");
  name->setObjectName("brandName");
  auto *status = new QLabel(platformStatus(online));
  status->setProperty("statusOnline", online);
  status->setObjectName("brandStatus");
  brandText->addWidget(name);
  brandText->addWidget(status);
  brandRow->addWidget(badge);
  brandRow->addLayout(brandText, 1);
  layout->addLayout(brandRow);

  // Nav list
  navList = new QListWidget;
  navList->setObjectName("navList");
  navList->setFrameShape(QFrame::NoFrame);
  navList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  navList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  navList->setIconSize(QSize(18, 18));
  navList->setSpacing(3);
  for (const auto *label : {"常规", "语音识别", "AI 润色", "错词本", "听写对比",
                            "外观", "云同步"}) {
    auto *item = new QListWidgetItem(QString::fromUtf8(label), navList);
    item->setSizeHint(QSize(186, 38));
  }
  layout->addWidget(navList, 1);

  // Bottom theme switcher
  auto *themeTitle = new QLabel("主题");
  themeTitle->setProperty("sectionMini", true);
  layout->addWidget(themeTitle);

  auto *seg = new QFrame;
  seg->setObjectName("themeSegment");
  auto *segLayout = new QHBoxLayout(seg);
  segLayout->setContentsMargins(3, 3, 3, 3);
  segLayout->setSpacing(2);
  themeGroup = new QButtonGroup(this);
  themeGroup->setExclusive(true);
  struct ThemeOpt {
    const char *id;
    const char *label;
  };
  for (const auto &opt : {ThemeOpt{"auto", "自动"}, ThemeOpt{"light", "浅色"},
                          ThemeOpt{"dark", "深色"}}) {
    auto *btn = new QPushButton(QString::fromUtf8(opt.label));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setProperty("segBtn", true);
    btn->setProperty("themeId", QString::fromLatin1(opt.id));
    if (themeMode == opt.id)
      btn->setChecked(true);
    themeGroup->addButton(btn);
    segLayout->addWidget(btn);
    connect(btn, &QPushButton::clicked, this,
            [this, id = QString::fromLatin1(opt.id)] {
              QString error;
              if (!source.setUi(settings, "settings_theme", id, error)) {
                setFeedback(error, "error");
                for (auto *button : themeGroup->buttons())
                  if (button->property("themeId").toString() == themeMode)
                    button->setChecked(true);
                return;
              }
              themeMode = id;
              applyTheme(this, navList, themeMode);
            });
  }
  layout->addWidget(seg);
  return rail;
}

void SettingsDialog::selectPage(Page page, const QString &pickedWrongWord) {
  navList->setCurrentRow(static_cast<int>(page));
  if (page == WordBookPage && !pickedWrongWord.isEmpty()) {
    wordbook->pick(pickedWrongWord);
  }
}
void SettingsDialog::loadAll() {
  if (!source.error.isEmpty()) {
    setFeedback(source.error, "error");
    saveButton->setEnabled(false);
    pageStack->setEnabled(false);
    return;
  }
#ifndef Q_OS_WIN
  if (!source.unified())
    legacy = snapshot(legacyError);
  loadFcitxIni();
#endif
  general->load(source);
  asr->load();
  polish->loadPolishJson();
  wordbook->loadWordBookJson();
  compare->refreshProfiles();
  appearance->reloadSkins(source.skin(settings));
}
#ifndef Q_OS_WIN
QMap<QString, QByteArray> SettingsDialog::snapshot(QString &error) const {
  QMap<QString, QByteArray> result;
  for (auto path :
       {fcitxPath, configDir + "ark.json", configDir + "asr.json",
        configDir + "corrections.json", configDir + "polish.enabled"}) {
    bool exists;
    const bool privateFile = path == configDir + "ark.json" ||
                             path == configDir + "asr.json";
    auto data = privateFile ? readOwnerOnlyFile(path, exists, error)
                            : readOwnedRegularFile(path, exists, error);
    if (!error.isEmpty()) {
      error = QFileInfo(path).fileName() + "：" + error;
      return {};
    }
    if (!exists)
      continue;
    result.insert(path, data);
    if (path == fcitxPath) {
      for (auto line : data.split('\n')) {
        line = line.trimmed();
        if (!line.isEmpty() && !line.startsWith('#') && !line.startsWith(';') &&
            !(line.startsWith('[') && line.endsWith(']')) &&
            line.indexOf('=') <= 0) {
          error = "Fcitx 配置格式错误";
          return {};
        }
      }
    } else if (path.endsWith(".json")) {
      auto json = QJsonDocument::fromJson(data);
      auto obj = json.object();
      QJsonObject root{{"schema_version", 1}};
      if (path.endsWith("ark.json")) {
        if (!obj.contains("profiles")) {
          obj["id"] = "legacy";
          obj = {{"profiles", QJsonArray{obj}}};
        }
        root["polish"] = obj;
      } else if (path.endsWith("asr.json"))
        root["asr"] = obj;
      else
        root["corrections"] = obj;
      if (!json.isObject() ||
          parseConfig(QJsonDocument(root).toJson(), error).isEmpty() ||
          !SyncModel::valid(SyncModel::project(root))) {
        error = QFileInfo(path).fileName() + " 格式错误，未升级";
        return {};
      }
    }
  }
  return result;
}
bool SettingsDialog::upgrade(const QJsonObject &doc, QString &error) {
  error = legacyError;
  if (!error.isEmpty())
    return false;
  auto bytes = QJsonDocument(doc).toJson();
  if (parseConfig(bytes, error).isEmpty() ||
      !SyncModel::valid(SyncModel::project(doc))) {
    error = "无法升级：配置格式错误";
    return false;
  }
  QTemporaryFile tmp(configDir + ".upgrade-XXXXXX");
  if (!QDir().mkpath(configDir) || !tmp.open() ||
      !tmp.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
      tmp.write(bytes) != bytes.size() || !tmp.flush()) {
    error = "无法写入统一配置";
    return false;
  }
  // link publishes the complete private file only if config.json is still
  // absent.
  if (snapshot(error) != legacy || !error.isEmpty() ||
      ::link(QFile::encodeName(tmp.fileName()).constData(),
             QFile::encodeName(source.path).constData()) != 0) {
    if (error.isEmpty())
      error = "旧配置已变更或无法创建统一配置，请重新打开设置";
    return false;
  }
  source.root = doc;
  return true;
}
void SettingsDialog::loadFcitxIni() {
  FcitxValues values;
  iniReadable = ::loadFcitxIni(fcitxPath, loadedIni, values, source.unified());
  if (!iniReadable) {
    setFeedback("无法读取 Fcitx5 配置文件（符号链接或权限不足）", "error");
    return;
  }
  general->loadIni(values, source.unified());
  if (!source.unified())
    asr->loadIni(values);
}
bool SettingsDialog::saveFcitxIni(QString &error) {
  if (!iniReadable) {
    selectPage(GeneralPage);
    error = "无法读取现有 voicetype.conf，拒绝覆盖保存";
    return false;
  }
  FcitxValues values;
  general->collectIni(values);
  asr->collectIni(values);
  if (!::saveFcitxIni(fcitxPath, loadedIni, values, error)) {
    selectPage(GeneralPage);
    return false;
  }
  return true;
}
#endif
void SettingsDialog::setFeedback(const QString &text, const QString &kind) {
  feedbackLabel->setText(text);
  feedbackLabel->setProperty("kind", kind);
  feedbackLabel->style()->unpolish(feedbackLabel);
  feedbackLabel->style()->polish(feedbackLabel);
}

void SettingsDialog::attachSync(WebDavSync &sync) {
  syncAttached_ = true;
  connect(this, &SettingsDialog::syncRequested, &sync, &WebDavSync::sync);
  connect(&sync, &WebDavSync::applied, this, &SettingsDialog::reloadFromDisk);
  connect(&sync, &WebDavSync::finished, this, &SettingsDialog::onSyncFinished);
}

void SettingsDialog::reloadFromDisk() {
  source = VoiceConfig(configDir);
  loadAll();
}

void SettingsDialog::onSyncFinished(const QString &error,
                                    const QString &warning) {
  if (!syncPending_) {
    cloud->refreshStatus();
    return;
  }
  syncPending_ = false;
  cloud->setSyncing(false);
  if (!error.isEmpty()) {
    setFeedback(pendingMode_ == WebDavSync::Automatic
                    ? QStringLiteral("配置已保存，同步失败：%1").arg(error)
                    : QStringLiteral("同步失败：%1").arg(error),
                "error");
  } else if (!warning.isEmpty()) {
    setFeedback(warning, "error");
  } else {
    setFeedback(pendingMode_ == WebDavSync::Automatic
                    ? QStringLiteral("配置已保存，已同步")
                    : QStringLiteral("云同步已完成"),
                "ok");
  }
}

void SettingsDialog::applied(WebDavSync::Mode mode) {
#ifndef Q_OS_WIN
  notifyFcitxReload();
#endif
  const bool runningSync = syncAttached_ && cloud->willSync(mode);
  if (runningSync) {
    syncPending_ = true;
    pendingMode_ = mode;
    cloud->setSyncing(true);
    setFeedback(mode == WebDavSync::Automatic
                    ? QStringLiteral("配置已保存，正在同步…")
                    : QStringLiteral("正在同步…"));
  } else {
    setFeedback("配置已保存", "ok");
  }
  emit settingsApplied();
  emit syncRequested(mode);
}

bool SettingsDialog::collectConfig(QJsonObject &doc, QString &error) {
  error = source.error;
  if (!error.isEmpty())
    return false;
  doc = source.root;
  doc["schema_version"] = 1;

#ifndef Q_OS_WIN
  if (!source.unified() && !iniReadable) {
    error = "无法读取 Fcitx5 配置，拒绝导出";
    return false;
  }
#endif
  if (!general->collect(doc, error)) {
    selectPage(GeneralPage);
    return false;
  }
  auto ui = doc.value("ui").toObject();
  ui["skin"] = skinName(source.skin(settings));
  if (ui.value("skin").toString().isEmpty())
    ui["skin"] = "classic";
  ui["settings_theme"] = themeMode;
  doc["ui"] = ui;
  return asr->saveAsrJson(error, &doc) && polish->savePolishJson(error, &doc) &&
         wordbook->saveWordBookJson(error, &doc);
}

bool SettingsDialog::exportConfig(const QString &path, QString &error) {
  QJsonObject doc;
  if (!collectConfig(doc, error))
    return false;
  const QFileInfo file(path);
  auto canonical = file.dir().canonicalPath();
  auto parent = canonical.isEmpty() ? file.absolutePath() : canonical;
  auto root = QFileInfo(source.path).dir().canonicalPath();
  if (root.isEmpty())
    root = QFileInfo(source.path).absolutePath();
  if (file.isSymLink() ||
      (parent.compare(root, Qt::CaseInsensitive) == 0 &&
       QStringList{"config.json", "webdav.json", "sync_state.json"}.contains(
           file.fileName(), Qt::CaseInsensitive)) ||
      parent.split('/').contains("conflicts", Qt::CaseInsensitive) ||
      file.absolutePath().split('/').contains("conflicts",
                                              Qt::CaseInsensitive)) {
    error = "请选择其他导出位置，不要覆盖当前配置";
    return false;
  }
  readConfigFile(path, error);
  return error.isEmpty() && writeConfigFile(path, doc, error);
}

bool SettingsDialog::importConfig(const QString &path, QString &error) {
  const auto doc = readConfigFile(path, error);
  if (doc.contains("webdav_schema_version") ||
      doc.contains("sync_state_version") ||
      doc.contains("sync_schema_version")) {
    error = "同步凭据、状态或云端文档不能作为配置导入";
    return false;
  }
  if (doc.isEmpty()) {
    if (error.isEmpty())
      error = "找不到要导入的配置";
    return false;
  }
#ifdef Q_OS_WIN
  if (!validateWinImport(doc, error))
    return false;
#endif
  if (!source.save(doc, error))
    return false;
  loadAll();
  emit skinChanged();
  const bool willSync = syncAttached_ && cloud->willSync(WebDavSync::Automatic);
  applied();
  if (!willSync)
    setFeedback("配置已导入", "ok");
  return true;
}

bool SettingsDialog::saveAll(WebDavSync::Mode mode) {
  QString error;
  if (!cloud->validate(error)) {
    selectPage(SyncPage);
    setFeedback(error, "error");
    return false;
  }
  if (source.unified()) {
    QJsonObject doc;
    if (!collectConfig(doc, error)) {
      setFeedback(error, "error");
      return false;
    }
    // Enabling WebDAV alone must not make stale credentials the newest edit.
    if (doc == source.root) {
      if (VoiceConfig(configDir).root != source.root) {
        setFeedback("配置已更改，请重新打开设置", "error");
        return false;
      }
    } else if (!source.save(doc, error)) {
      setFeedback(error, "error");
      return false;
    }
#ifndef Q_OS_WIN
  } else if (VoiceConfig(configDir).unified()) {
    setFeedback("配置来源已更改，请重新打开设置", "error");
    return false;
  } else if (cloud->enabled()) {
    QJsonObject doc;
    if (!collectConfig(doc, error) || !upgrade(doc, error)) {
      setFeedback(error, "error");
      return false;
    }
  } else if (!saveFcitxIni(error) || !asr->saveAsrJson(error) ||
             !polish->savePolishJson(error) ||
             !wordbook->saveWordBookJson(error)) {
    setFeedback(error, "error");
    return false;
  } else {
    legacy = snapshot(legacyError);
#endif
  }
  if (!cloud->save(error)) {
    setFeedback(error, "error");
    return false;
  }
  applied(mode);
  return true;
}
