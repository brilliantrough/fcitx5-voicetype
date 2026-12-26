#include "settings_dialog.h"
#include "appearance_page.h"
#include "asr_page.h"
#include "compare_page.h"
#include "config/secure_io.h"
#include "general_page.h"
#include "platform_hooks.h"
#include "polish_page.h"
#include "settings_theme.h"
#include "wordbook_page.h"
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
  setWindowTitle("VoiceType · 语音输入设置");
  resize(920, 650);
  setMinimumSize(780, 560);
  themeMode = source.theme(settings);
  if (themeMode != "light" && themeMode != "dark")
    themeMode = "auto";
  buildUi(recent);
  applyTheme(this, navList, themeMode);
  loadAll();
}

QString SettingsDialog::quickMenuStyle(const VoiceConfig &config,
                                       const QSettings &settings) {
  const auto mode = config.theme(settings);
  const bool dark =
      mode == "dark" ||
      (mode != "light" &&
       QApplication::palette().color(QPalette::Window).lightness() < 128);
  const QString bg = dark ? "#161920" : "#ffffff";
  const QString border = dark ? "#2a303d" : "#e2e6ec";
  const QString divider = dark ? "#232834" : "#eef0f4";
  const QString text = dark ? "#f4f4f5" : "#18181b";
  const QString muted = dark ? "#9ca3af" : "#64748b";
  const QString hover = dark ? "#212734" : "#f3f5f8";
  const QString accent = dark ? "#3b82f6" : "#2563eb";
  const QString accentSoft = dark ? "#172554" : "#eff6ff";
  const QString readyBg = dark ? "#052e16" : "#ecfdf5";
  const QString readyText = dark ? "#4ade80" : "#047857";
  const QString offBg = dark ? "#242936" : "#f1f5f9";

  return QStringLiteral(
             "QFrame#quickCard{background:%1;border:1px solid "
             "%2;border-radius:12px;}"
             "QLabel{color:%4;background:transparent;font-size:12.5px;}"
             "QLabel#menuTitle{font-size:13px;font-weight:600;}"
             "QLabel[muted=\"true\"]{color:%5;font-size:11.5px;}"
             "QLabel[section=\"true\"]{color:%5;font-size:11px;font-weight:600;"
             "padding:2px 6px;}"
             "QLabel[pill=\"on\"]{background:%9;color:%10;border-radius:8px;"
             "padding:1px 7px;font-size:11px;font-weight:600;}"
             "QLabel[pill=\"off\"]{background:%11;color:%5;border-radius:8px;"
             "padding:1px 7px;font-size:11px;}"
             "QFrame#divider{background:%3;max-height:1px;min-height:1px;"
             "border:0;}"
             "QPushButton[menuRow=\"true\"]{background:transparent;color:%4;"
             "border:0;border-radius:8px;padding:6px "
             "8px;text-align:left;font-size:12.5px;}"
             "QPushButton[menuRow=\"true\"]:hover{background:%6;}"
             "QPushButton[menuRow=\"true\"][active=\"true\"]{background:%8;"
             "color:%7;font-weight:600;}"
             "QPushButton#closeBtn{background:transparent;color:%5;border:0;"
             "border-radius:6px;padding:2px 6px;font-size:13px;}"
             "QPushButton#closeBtn:hover{background:%6;color:%4;}"
             "QPushButton#openSettingsBtn{background:%7;color:#ffffff;border:0;"
             "border-radius:8px;padding:7px "
             "12px;font-size:12.5px;font-weight:600;}"
             "QPushButton#openSettingsBtn:hover{background:%12;}")
      .arg(bg, border, divider, text, muted, hover, accent, accentSoft, readyBg)
      .arg(readyText, offBg, dark ? "#60a5fa" : "#1d4ed8");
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
  headerLayout->setContentsMargins(28, 18, 28, 14);
  headerLayout->setSpacing(3);
  pageTitle = new QLabel;
  pageTitle->setObjectName("pageTitle");
  pageSubtitle = new QLabel;
  pageSubtitle->setProperty("mutedText", true);
  headerLayout->addWidget(pageTitle);
  headerLayout->addWidget(pageSubtitle);
  rightLayout->addWidget(header);

  // Stacked pages
  pageStack = new QStackedWidget;

  general = new vt::GeneralPage(settings, source.unified());
  asr = new vt::AsrPage(source, configDir);
  polish = new vt::PolishPage(source, configDir);
  wordbook = new vt::WordBookPage(source, configDir);
  compare = new vt::ComparePage(recent);
  appearance = new vt::AppearancePage(configDir);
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
            if (importConfig(path, error))
              accept();
            else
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

  auto *cancelBtn = new QPushButton("取消");
  cancelBtn->setObjectName("secondaryBtn");
  cancelBtn->setCursor(Qt::PointingHandCursor);
  saveButton = new QPushButton("保存并应用");
  saveButton->setObjectName("primaryBtn");
  saveButton->setCursor(Qt::PointingHandCursor);
  footerLayout->addWidget(cancelBtn);
  footerLayout->addWidget(saveButton);
  rightLayout->addWidget(footer);

  root->addWidget(right, 1);

  connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
  connect(saveButton, &QPushButton::clicked, this, [this] {
    if (saveAll())
      accept();
  });

  static const std::pair<const char *, const char *> headers[] = {
      {"常规与听写",
       "配置触发快捷键、麦克风设备、专业热词与识别上下文，保存后自动重载"},
      {"语音识别 (ASR)",
       "选择流式语音识别引擎并管理服务商密钥；当前默认使用火"
       "山引擎豆包流式识别"},
      {"AI 文本润色",
       "支持火山方舟、OpenAI Chat Completions 与 Anthropic Messages "
       "协议，可接入思考链推理模型"},
      {"个人错词本",
       "针对常被误识别的专有名词进行本地纠错，并在开启润色时附带为上下文参考"},
      {"听写对比",
       "对照最近一次语音识别原文与实际上屏文字（仅存内存），拖选错"
       "词可一键加入错词本"},
      {"外观与皮肤", "实时预览并切换桌面悬浮条皮肤，查看常用听写操作说明"},
  };
  connect(navList, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= pageStack->count())
      return;
    pageStack->setCurrentIndex(row);
    pageTitle->setText(QString::fromUtf8(headers[row].first));
    pageSubtitle->setText(QString::fromUtf8(headers[row].second));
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
  for (const auto *label : {"常规与听写", "语音识别", "AI 润色", "个人错词本",
                            "听写对比", "外观与皮肤"}) {
    auto *item = new QListWidgetItem(QString::fromUtf8(label), navList);
    item->setSizeHint(QSize(186, 38));
  }
  layout->addWidget(navList, 1);

  // Bottom theme switcher
  auto *themeTitle = new QLabel("界面外观");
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

  const auto shortDir = configDir.startsWith(QDir::homePath() + '/')
                            ? "~" + configDir.mid(QDir::homePath().size())
                            : configDir;
  auto *dirHint = new QLabel("配置目录：" + shortDir);
  dirHint->setProperty("mutedText", true);
  dirHint->setWordWrap(true);
  layout->addWidget(dirHint);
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
  loadFcitxIni();
#endif
  general->load(source);
  asr->load();
  polish->loadPolishJson();
  wordbook->loadWordBookJson();
  appearance->reloadSkins(source.skin(settings));
}
#ifndef Q_OS_WIN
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

void SettingsDialog::applied() {
#ifndef Q_OS_WIN
  notifyFcitxReload();
#endif
  setFeedback("配置已保存", "ok");
  emit settingsApplied();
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
  if (QFileInfo(path).absoluteFilePath().compare(
          QFileInfo(source.path).absoluteFilePath(), Qt::CaseInsensitive) ==
      0) {
    error = "请选择其他导出位置，不要覆盖当前配置";
    return false;
  }
  readConfigFile(path, error);
  return error.isEmpty() && writeConfigFile(path, doc, error);
}

bool SettingsDialog::importConfig(const QString &path, QString &error) {
  const auto doc = readConfigFile(path, error);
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
  emit skinChanged();
  applied();
  return true;
}

bool SettingsDialog::saveAll() {
  QString error;
  if (source.unified()) {
    QJsonObject doc;
    if (!collectConfig(doc, error) || !source.save(doc, error)) {
      setFeedback(error, "error");
      return false;
    }
#ifndef Q_OS_WIN
  } else if (VoiceConfig(configDir).unified()) {
    setFeedback("配置来源已更改，请重新打开设置", "error");
    return false;
  } else if (!saveFcitxIni(error) || !asr->saveAsrJson(error) ||
             !polish->savePolishJson(error) ||
             !wordbook->saveWordBookJson(error)) {
    setFeedback(error, "error");
    return false;
#endif
  }
  applied();
  return true;
}
