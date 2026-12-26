#include "ui/ui_style.h"
#include "ui/skin_store.h"
#include "config/quick_ops.h"
#include "linux/bar/bar_position.h"
#include "settings/settings_dialog.h"
#include "ui/skin_picker.h"
#include "updater/updater.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include "windows/win_preview.h"
#include "windows/win_hotkey_parse.h"
#include "windows/win_secfile.h"
#include <QProcess>
#endif

int main(int argc, char **argv) {
  QTemporaryDir dir;
  if (!dir.isValid())
    qFatal("Cannot create isolated skin directory");
  QFile outputs(dir.filePath("screens.conf"));
  if (!outputs.open(QIODevice::WriteOnly))
    qFatal("Cannot configure Qt offscreen outputs");
  outputs.write(R"({"screens":[{"name":"left","width":1920,"height":1080},
    {"name":"right","x":1920,"width":1920,"height":1080}]})");
  outputs.close();
  qunsetenv("QT_SCALE_FACTOR");
  qunsetenv("QT_SCREEN_SCALE_FACTORS");
  const auto originalPath = QDir::currentPath();
  if (!QDir::setCurrent(dir.path()))
    qFatal("Cannot enter temporary directory");
  qputenv("QT_QPA_PLATFORM", "offscreen:configfile=screens.conf");
  vt::configureHighDpi();
  QApplication app(argc, argv);
  vt::applyAppFont(app);
  if (QGuiApplication::highDpiScaleFactorRoundingPolicy() !=
      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough)
    qFatal("Expected PassThrough HiDPI scale rounding policy");
  auto assertCrispFonts = [&] {
    if (app.font().hintingPreference() != QFont::PreferNoHinting ||
        !(app.font().styleStrategy() & QFont::PreferAntialias))
      qFatal("App font lost PreferNoHinting or PreferAntialias");
    for (const char *cls : {"QAbstractItemView", "QMenu", "QMenuBar",
                            "QMessageBox", "QStatusBar"}) {
      if (app.font(cls).hintingPreference() != QFont::PreferNoHinting)
        qFatal("Per-class font lost PreferNoHinting: %s", cls);
    }
  };
  assertCrispFonts();
  if (!QDir::setCurrent(originalPath))
    qFatal("Cannot restore working directory");
  const auto ini = dir.filePath("settings.ini");
  QSettings settings(ini, QSettings::IniFormat);
  settings.setValue("position", QPoint(7, 9));
  const auto themes = dir.filePath("themes");
  if (!QDir().mkpath(themes))
    qFatal("Cannot create isolated theme directory");
  SkinStore store(settings,dir.path());
  SkinPicker picker(themes);
  picker.reload(settings.value("skin").toString());
  QObject::connect(&picker,&SkinPicker::skinSelected,&store,[&](const QString &id){settings.setValue("skin",id);store.reload();});
  auto *list = picker.findChild<QListWidget *>();
  const auto builtins = QDir(":/themes").entryList({"*.json"});
  if (!list || builtins.size() < 3 || list->count() != builtins.size() ||
      list->currentItem()->data(Qt::UserRole) != "builtin/classic.json")
    qFatal("Missing or invalid built-in skin");

  BarView view;
  view.mode = "idle";
  view.profileLabel = QStringLiteral("火山方舟");
  const auto classic = store.current().layout(view);
  if (classic.size.height() != 30 || !classic.polish.contains(48, 15) ||
      classic.profile.isEmpty() || classic.settings.isEmpty() ||
      classic.profile.left() != classic.polish.right() + 1 ||
      classic.settings.left() != classic.profile.right() + 1 ||
      classic.size.width() != classic.settings.right() + 1)
    qFatal("Incorrect compact layout or foreground controls");
  const auto mist = Skin::load(":/themes/mist.json").value();
  const auto mistIdle = mist.layout(view);
  if (mistIdle.size.height() != 30 || mistIdle.profile.isEmpty() ||
      mistIdle.settings.isEmpty() || mistIdle.grip.isEmpty())
    qFatal("Unexpected mist idle footprint");
  const auto jade = Skin::load(":/themes/jade.json").value();
  const auto jadeIdle = jade.layout(view);
  if (jadeIdle.size.height() != 28 || jadeIdle.settings.left() != 0 ||
      jadeIdle.profile.left() != jadeIdle.settings.right() + 1)
    qFatal("Unexpected jade idle footprint");
  view.mode = "recording";
  const auto live = mist.layout(view);
  if (live.size != QSize(156, 30) || !live.cancel.contains(142, 15))
    qFatal("Incorrect recording layout or cancel target");
  view.mode = "idle";

  const BarPosition start{app.primaryScreen(), {1690, 310}};
  const QPoint press(15, 22);
  const auto right = start.dragged({860, 22}, press);
  if (right.screen->name() != "right" ||
      right.bounded(classic.size) != QPoint(615, 310))
    qFatal("Pointer crossing the seam was clamped to the first output");
  const auto back = right.dragged({-933, 90}, press);
  if (back.screen != start.screen ||
      back.bounded(classic.size) != QPoint(1587, 378))
    qFatal("Dragging back lost the screen origin or grab offset");
  if (start.dragged({229, 22}, press).bounded(classic.size).x() !=
          start.screen->size().width() - classic.size.width() ||
      start.dragged({230, 22}, press).bounded(classic.size).x() != 0)
    qFatal("Switch outputs at the pointer, not the edge of the bar");

  QFile source(":/themes/classic.json");
  if (!source.open(QIODevice::ReadOnly))
    qFatal("Missing classic template");
  auto skin = QJsonDocument::fromJson(source.readAll()).object();
  skin["height"] = 44;
  skin["name"] = "本地测试";
  skin["idle"] = "polish mic";
  skin["recording"] = "cancel wave timer mic";
  const auto path = themes + "/classic.json";
  auto save = [&] {
    QFile file(path);
    const auto data = QJsonDocument(skin).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
      qFatal("Cannot write synthetic skin");
    file.close();
    picker.refresh();
    store.reload();
  };
  save();
  if (list->count() != builtins.size() + 1)
    qFatal("New skin not discovered");
  list->itemClicked(list->item(builtins.size()));
  settings.sync();
  QSettings restored(ini, QSettings::IniFormat);
  SkinStore restarted(restored,dir.path());
  view.notice = "已纠错";
  auto idle = restarted.current().layout(view);
  if (idle.mic.width() != 40 || idle.polish.width() != 37 ||
      restored.value("position").toPoint() != QPoint(7, 9) ||
      !idle.polish.contains(15, 22) ||
      idle.notice.left() != idle.mic.right() + 1)
    qFatal("Selection, position or notice geometry not preserved");
  view.mode = "recording";
  if (!store.current().layout(view).cancel.contains(18, 22))
    qFatal("Cancel target did not move with the skin");
  skin["height"] = 50;
  save();
  if (store.current().height != 50)
    qFatal("Reload ignored the selected skin");
  skin["busy"] = "mic label";
  save();
  if (store.current().height != classic.size.height() ||
      list->count() != builtins.size())
    qFatal("A missing cancel control must trigger fallback");

  // Exercise unified SettingsDialog round-trip (Fcitx INI + asr.json + ark.json
  // + 0600 perms).
  if (normalizePolishEndpoint("openai_chat",
                                              "https://api.example/v1/") !=
          "https://api.example/v1/chat/completions" ||
      normalizePolishEndpoint("anthropic_messages",
                                              "https://claude.example") !=
          "https://claude.example/v1/messages")
    qFatal("Unexpected polish endpoint normalization");

  QTemporaryDir cfgRoot;
  if (!cfgRoot.isValid())
    qFatal("Cannot create isolated config directory");
  const QString voiceDir = cfgRoot.filePath("VoiceType");
  const QString fcitxIni = cfgRoot.filePath("fcitx5/conf/voicetype.conf");
#ifndef Q_OS_WIN
  QDir().mkpath(voiceDir);
  QDir().mkpath(QFileInfo(fcitxIni).absolutePath());
  {
    QFile iniFile(fcitxIni);
    if (!iniFile.open(QIODevice::WriteOnly))
      qFatal("Cannot seed fcitx config");
    iniFile.write("ArkApiKey=ark-seed\nHotwords=Rust\n[Hotkey]\n0=F8\n");
  }
  {
    QFile arkFile(voiceDir + "/ark.json");
    if (!arkFile.open(QIODevice::WriteOnly))
      qFatal("Cannot seed ark.json");
    arkFile.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    arkFile.write(R"({"api_key":"old-key","model":"doubao-seed"})");
  }
  SettingsDialog dlg(settings, voiceDir, fcitxIni, true);
  dlg.selectPage(SettingsDialog::PolishPage);
  auto *profileList = dlg.findChild<QListWidget *>("profileList");
  auto *setActiveBtn = dlg.findChild<QPushButton *>("setActiveProfileBtn");
  if (!profileList || !setActiveBtn || profileList->count() != 3)
    qFatal("Expected 3 starter polish profiles");
  // Switch to Anthropic instance (index 2), set its own key/model, and activate
  // it without clobbering VolcEngine.
  profileList->setCurrentRow(2);
  auto edits = dlg.findChildren<QLineEdit *>();
  QLineEdit *keyEdit = nullptr;
  QLineEdit *modelEdit = nullptr;
  for (auto *e : edits) {
    if (e->placeholderText().contains("本实例独立的 API Key"))
      keyEdit = e;
    if (e->placeholderText().contains("claude-sonnet"))
      modelEdit = e;
  }
  if (!keyEdit || !modelEdit)
    qFatal("Missing polish instance key/model editors");
  keyEdit->setText("ant-key-2");
  modelEdit->setText("claude-sonnet-4-5");
  setActiveBtn->click();
  if (!dlg.saveAll())
    qFatal("SettingsDialog::saveAll failed");

  QFile savedArk(voiceDir + "/ark.json");
  if (!savedArk.open(QIODevice::ReadOnly))
    qFatal("Missing saved ark.json");
  if ((QFileInfo(savedArk).permissions() &
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
        QFile::WriteOther)) != 0)
    qFatal("ark.json must stay 0600");
  const auto arkDoc = QJsonDocument::fromJson(savedArk.readAll()).object();
  const auto profiles = arkDoc["profiles"].toArray();
  if (arkDoc["active_profile"].toString() != "anthropic_messages" ||
      profiles.size() != 3)
    qFatal(
        "ark.json did not persist active_profile and multi-instance profiles");
  const auto volcObj = profiles.at(0).toObject();
  const auto antObj = profiles.at(2).toObject();
  if (volcObj["api_key"].toString() != "old-key" ||
      volcObj["model"].toString() != "doubao-seed" ||
      antObj["api_key"].toString() != "ant-key-2" ||
      antObj["model"].toString() != "claude-sonnet-4-5")
    qFatal("Multi-instance save lost or clobbered per-provider credentials");

  // Reopen multi-profile ark.json, test ComparePage clear, quick-menu helpers,
  // and adding a 4th profile.
  RecentComparison sample{"润色完成 · 0.88 秒", "识别蓝图原文",
                          "润色后上屏文字"};
  SettingsDialog dlg2(settings, voiceDir, fcitxIni, true, sample);
  bool cleared = false;
  QObject::connect(&dlg2, &SettingsDialog::comparisonCleared,
                   [&] { cleared = true; });
  dlg2.selectPage(SettingsDialog::ComparePage);
  for (auto *btn : dlg2.findChildren<QPushButton *>()) {
    if (btn->text() == "清除本次记录") {
      btn->click();
      break;
    }
  }
  if (!cleared)
    qFatal("ComparePage clear button did not emit comparisonCleared");

  dlg2.selectPage(SettingsDialog::PolishPage);
  auto *profileList2 = dlg2.findChild<QListWidget *>("profileList");
  if (!profileList2 || profileList2->count() != 3 ||
      profileList2->currentRow() != 2)
    qFatal("Reloading multi-profile ark.json did not restore active profile");
  for (auto *btn : dlg2.findChildren<QPushButton *>()) {
    if (btn->text() == "+ 新建实例") {
      btn->click();
      break;
    }
  }
  if (profileList2->count() != 4 || !dlg2.saveAll())
    qFatal("Adding custom polish instance failed");
  QFile savedArk2(voiceDir + "/ark.json");
  if (!savedArk2.open(QIODevice::ReadOnly) ||
      QJsonDocument::fromJson(savedArk2.readAll())
              .object()["profiles"]
              .toArray()
              .size() != 4)
    qFatal("Second multi-instance save did not persist all 4 profiles");

  // Exercise quick-menu helpers: switch active polish profile, toggle wordbook
  // preserving words + 0600, and reject invalid/symlink inputs.
  QString helperErr;
  if (vt::switchActivePolishProfile(voiceDir, "", helperErr))
    qFatal("Empty profileId must be rejected");
  if (!vt::switchActivePolishProfile(voiceDir, "volc_ark",
                                                 helperErr))
    qFatal("switchActivePolishProfile failed");
  if ((QFileInfo(voiceDir + "/ark.json").permissions() &
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
        QFile::WriteOther)) != 0)
    qFatal("switchActivePolishProfile must preserve 0600");
  const auto quickList = vt::readQuickProfiles(voiceDir);
  if (quickList.size() != 4 || !quickList[0].active || quickList[2].active ||
      quickList[2].model != "claude-sonnet-4-5")
    qFatal("Quick profile switch lost profiles or failed to activate volc_ark");

  {
    QFile wb(voiceDir + "/corrections.json");
    if (!wb.open(QIODevice::WriteOnly))
      qFatal("Cannot seed corrections.json");
    wb.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    wb.write(R"({"enabled":true,"words":{"蓝图":"Blue"}})");
  }
  if (!vt::toggleWordBookEnabled(voiceDir, false, helperErr) ||
      vt::readWordBookEnabled(voiceDir) !=
          std::optional<bool>(false))
    qFatal("toggleWordBookEnabled failed");
  {
    QFile wb(voiceDir + "/corrections.json");
    if (!wb.open(QIODevice::ReadOnly))
      qFatal("Cannot read toggled corrections.json");
    if ((QFileInfo(wb).permissions() &
         (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
          QFile::WriteOther)) != 0)
      qFatal("toggleWordBookEnabled must preserve 0600");
    const auto wbObj = QJsonDocument::fromJson(wb.readAll()).object();
    if (wbObj["words"].toObject()["蓝图"].toString() != "Blue")
      qFatal("toggleWordBookEnabled lost existing wordbook entries");
  }
  SettingsDialog migrate(settings, voiceDir, fcitxIni, true);
  const auto legacyDir = cfgRoot.filePath("legacy-export");
  if (!migrate.exportConfig(legacyDir + "/config.json", helperErr) ||
      VoiceConfig(legacyDir)
              .root.value("asr")
              .toObject()["volcengine"]
              .toObject()["ark_api_key"] != "ark-seed" ||
      QFileInfo::exists(voiceDir + "/config.json"))
    qFatal("Legacy export lost key or switched modes");
  // Corrupted non-string wordbook value must be rejected without overwrite.
  {
    QFile wb(voiceDir + "/corrections.json");
    if (!wb.open(QIODevice::WriteOnly))
      qFatal("Cannot write corrupted corrections.json");
    wb.write(R"({"enabled":true,"words":{"a":123}})");
  }
  if (vt::readWordBookEnabled(voiceDir).has_value() ||
      vt::toggleWordBookEnabled(voiceDir, false, helperErr))
    qFatal("Corrupted wordbook must be rejected");
  // Symlink ark.json must be rejected.
  QTemporaryDir symDir;
  if (!symDir.isValid())
    qFatal("Cannot create symlink test dir");
  if (!QFile::link(voiceDir + "/ark.json", symDir.filePath("ark.json")) ||
      !vt::readQuickProfiles(symDir.path()).isEmpty() ||
      vt::switchActivePolishProfile(symDir.path(), "volc_ark",
                                                helperErr))
    qFatal("Symlink ark.json must be rejected");

  QFile savedAsr(voiceDir + "/asr.json");
  if (!savedAsr.open(QIODevice::ReadOnly))
    qFatal("Missing saved asr.json");
  if ((QFileInfo(savedAsr).permissions() &
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
        QFile::WriteOther)) != 0)
    qFatal("asr.json must stay 0600");
  const auto asrDoc = QJsonDocument::fromJson(savedAsr.readAll()).object();
  if (asrDoc["provider"].toString() != "volcengine" ||
      !asrDoc["openai_realtime"].isObject() || !asrDoc["iflytek"].isObject() ||
      !asrDoc["local_onnx"].isObject())
    qFatal("asr.json missing preset providers");

  QFile savedIni(fcitxIni);
  if (!savedIni.open(QIODevice::ReadOnly))
    qFatal("Missing saved fcitx ini");
  const QString iniText = QString::fromUtf8(savedIni.readAll());
  if (!iniText.contains("ArkApiKey=ark-seed") || !iniText.contains("0=F8"))
    qFatal("Fcitx INI round-trip lost existing credentials or hotkey");

#endif
  // No legacy settings may be read, mixed into or changed by this path.
  const auto file = voiceDir + "/config.json";
  const auto key = QStringLiteral("Ctrl+Alt+Space");
  QString problem;
  auto initial = QJsonDocument::fromJson(R"({
    "schema_version":1,
    "general":{"hotkey":"Ctrl+Alt+Space","audio_device":"Test microphone",
               "audio_pre_roll":true,"injection_mode":"clipboard","hotwords":["VoiceType"]},
    "asr":{"volcengine":{"plan_url":"wss://example.invalid","ark_api_key":""}},
    "polish":{"active_profile":"a","profiles":[
      {"id":"a","model":"mock","api_key":"first","thinking_budget":0},
      {"id":"b","protocol":"anthropic_messages","model":"mock-2","api_key":"second","thinking_budget":3072}]},
    "corrections":{"words":{"蓝图":"Blue"}},
    "ui":{"skin":"jade","settings_theme":"dark","preview_position":"caret"}
  })")
                     .object();
  auto seed = [&](const QByteArray &data) {
#ifdef Q_OS_WIN
    std::string reason;
    if (!vt::writePrivateFileAtomic(file.toStdWString(), data.toStdString(),
                                    reason))
      qFatal("Cannot write private test configuration");
#else
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly) ||
        !f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        f.write(data) != data.size())
      qFatal("Cannot seed private configuration");
#endif
  };
  seed(QJsonDocument(initial).toJson());
  if (vt::readPolishEnabled(voiceDir) !=
          std::optional<bool>(false) ||
      vt::readWordBookEnabled(voiceDir) !=
          std::optional<bool>(false))
    qFatal("Absent unified switches must be off");
  SettingsDialog unified(settings, voiceDir, fcitxIni, true);
  assertCrispFonts();
  unified.ensurePolished();
  auto *pageTitle = unified.findChild<QLabel *>("pageTitle");
  auto *navList = unified.findChild<QListWidget *>("navList");
  if (pageTitle)
    pageTitle->ensurePolished();
  if (navList)
    navList->ensurePolished();
  if (unified.font().hintingPreference() != QFont::PreferNoHinting ||
      unified.styleSheet().contains("font-family", Qt::CaseInsensitive) ||
      !pageTitle ||
      pageTitle->font().hintingPreference() != QFont::PreferNoHinting ||
      !navList ||
      navList->font().hintingPreference() != QFont::PreferNoHinting ||
      vt::quickMenuStyleSheet(VoiceConfig(voiceDir).theme(settings))
          .contains("font-family", Qt::CaseInsensitive))
    qFatal("SettingsDialog or quickMenuStyle overrode PreferNoHinting font");
  if (!unified.findChild<QPushButton *>("checkUpdateBtn") ||
      !unified.findChild<QCheckBox *>("autoCheckUpdates"))
    qFatal("Missing in-app update controls in SettingsDialog");

  // Exercise GitHub Release updater parsing, URL/filename sanitization,
  // SHA-256 parsing, and UpdateDialog font hinting offline.
  if (vt::UpdateManager::normalizeVersion("v0.2.1-beta") != "0.2.1" ||
      vt::UpdateManager::normalizeVersion("v0.2.1+build1") != "0.2.1" ||
      !vt::UpdateManager::isNewerVersion("v0.2.1+build1", "0.2.0") ||
      !vt::UpdateManager::isNewerVersion("v0.2.1", "0.2.0") ||
      !vt::UpdateManager::isNewerVersion("v1.0.0", "0.9.9") ||
      vt::UpdateManager::isNewerVersion("v0.2.0", "0.2.0") ||
      vt::UpdateManager::isNewerVersion("v0.1.9", "0.2.0"))
    qFatal("Unexpected UpdateManager version comparison");
  if (vt::UpdateManager::sanitizeAssetFileName("voicetype-v0.3.0-win64-setup.exe") !=
          "voicetype-v0.3.0-win64-setup.exe" ||
      !vt::UpdateManager::sanitizeAssetFileName("../evil.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a/b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a\\b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("a:b.exe").isEmpty() ||
      !vt::UpdateManager::sanitizeAssetFileName("setup;calc.exe").isEmpty())
    qFatal("UpdateManager failed to sanitize asset filenames");
  if (!vt::UpdateManager::isAllowedHttpsUrl(QUrl(
          "https://github.com/brilliantrough/fcitx5-voicetype/releases/tag/"
          "v0.3.0")) ||
      !vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://objects.githubusercontent.com/asset")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("http://github.com/brilliantrough/fcitx5-voicetype")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("file:///C:/Windows/calc.exe")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://evil.example/setup.exe")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://evil@github.com/a")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://github.com:8443/a")) ||
      vt::UpdateManager::isAllowedHttpsUrl(
          QUrl("https://github.com.evil.com/a")))
    qFatal("UpdateManager URL allowlist check failed");
  const QByteArray fakeRelease = R"JSON({
    "tag_name": "v0.3.0",
    "name": "VoiceType v0.3.0",
    "body": "- In-app updater\n- HiDPI fonts",
    "html_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/tag/v0.3.0",
    "assets": [
      {"name": "voicetype-v0.3.0-win64-setup.exe",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-win64-setup.exe",
       "size": 13000000},
      {"name": "voicetype-v0.3.0-win64-portable.zip",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-win64-portable.zip",
       "size": 17000000},
      {"name": "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz",
       "size": 5200000},
      {"name": "SHA256SUMS.txt",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/SHA256SUMS.txt",
       "size": 200},
      {"name": "../evil-setup.exe",
       "browser_download_url": "https://github.com/brilliantrough/fcitx5-voicetype/releases/download/v0.3.0/evil.exe",
       "size": 10},
      {"name": "hijack-setup.exe",
       "browser_download_url": "https://evil.example/hijack-setup.exe",
       "size": 10}
    ]
  })JSON";
  const auto rel = vt::UpdateManager::parseGitHubRelease(fakeRelease);
  if (rel.version != "0.3.0" ||
      rel.installerAsset.name != "voicetype-v0.3.0-win64-setup.exe" ||
      rel.portableAsset.name != "voicetype-v0.3.0-win64-portable.zip" ||
      rel.linuxBundleAsset.name !=
          "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz" ||
      rel.checksumAsset.name != "SHA256SUMS.txt" ||
      !rel.hasDirectDownload() ||
      rel.preferredAssetForPlatform(true).name !=
          "voicetype-v0.3.0-win64-setup.exe" ||
      rel.preferredAssetForPlatform(false).name !=
          "voicetype-v0.3.0-linux-x86_64-ubuntu2604.tar.gz")
    qFatal("Unexpected GitHub Release parsing result");
  auto noSum = rel;
  noSum.checksumAsset = {};
  if (noSum.hasDirectDownload())
    qFatal("Direct download must require SHA256SUMS.txt");
  auto zipOnly = rel;
  zipOnly.installerAsset = {};
  if (zipOnly.preferredAssetForPlatform(true).name !=
      "voicetype-v0.3.0-win64-portable.zip")
    qFatal("Windows should fall back to portable zip when installer is absent");
  const QByteArray fakeSums =
      "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef  voicetype-v0.3.0-win64-setup.exe\r\n"
      "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210 *voicetype-v0.3.0-win64-portable.zip\r\n";
  if (vt::UpdateManager::parseSha256ForFile(fakeSums,
                                            "voicetype-v0.3.0-win64-setup.exe") !=
          "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" ||
      vt::UpdateManager::parseSha256ForFile(
          fakeSums, "voicetype-v0.3.0-win64-portable.zip") !=
          "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210" ||
      !vt::UpdateManager::parseSha256ForFile(fakeSums, "missing.exe").isEmpty())
    qFatal("Unexpected SHA256SUMS parsing result");
  {
    vt::UpdateDialog updateDlg(settings, rel);
    assertCrispFonts();
    if (updateDlg.font().hintingPreference() != QFont::PreferNoHinting ||
        updateDlg.styleSheet().contains("font-family", Qt::CaseInsensitive))
      qFatal("UpdateDialog broke PreferNoHinting font contract");
  }
  {
    QPointer<vt::UpdateDialog> tracked;
    {
      vt::UpdateManager mgr(settings);
      mgr.showUpdateDialog(rel, nullptr);
      for (auto *w : QApplication::topLevelWidgets())
        if (auto *d = qobject_cast<vt::UpdateDialog *>(w))
          tracked = d;
      if (!tracked)
        qFatal("UpdateManager did not open UpdateDialog");
    }
    QCoreApplication::processEvents();
    if (tracked)
      qFatal("UpdateManager destructor leaked unparented UpdateDialog");
  }
  auto *instances = unified.findChild<QListWidget *>("profileList");
  auto *skins = unified.findChild<QListWidget *>("skinList");
  if (!instances || instances->count() != 2 || !skins ||
      !skins->currentItem() ||
      skins->currentItem()->data(Qt::UserRole) != "builtin/jade.json")
    qFatal("Failed to restore unified profiles or skin");
#ifdef Q_OS_WIN
  auto *preRoll = unified.findChild<QCheckBox *>("audioPreRoll");
  auto *injection = unified.findChild<QComboBox *>("injectionMode");
  auto *previewPos = unified.findChild<QComboBox *>("previewPosition");
  auto *devices = unified.findChild<QComboBox *>("audioDevice");
  auto *hotkey = unified.findChild<QLineEdit *>("hotkey");
  const auto parsed = vt::parseHotkey(key.toStdString());
  if (!parsed || parsed->modifiers != (MOD_CONTROL | MOD_ALT) ||
      parsed->key != VK_SPACE || !preRoll || !preRoll->isChecked() ||
      !injection || injection->currentData() != "clipboard" || !previewPos ||
      previewPos->currentData() != "caret" || !devices ||
      devices->currentText() != "Test microphone" || !hotkey ||
      hotkey->text() != key)
    qFatal("Missing Windows settings or wrong hotkey");
  if (!VoiceConfig::validPreviewPosition("bar") ||
      !VoiceConfig::validPreviewPosition("bottom") ||
      !VoiceConfig::validPreviewPosition("caret") ||
      !VoiceConfig::validPreviewPosition("off") ||
      VoiceConfig::validPreviewPosition("sideways") ||
      vt::parsePreviewPosition("unknown") != vt::PreviewPosition::Bar)
    qFatal("Unexpected previewPosition validator behavior");
  {
    vt::PreviewAnchorInput in;
    in.cardWidthPx = 320;
    in.cardHeightPx = 100;
    in.workArea = {0, 0, 1920, 1040};
    in.gapPx = 8;
    in.edgeMarginPx = 8;
    in.bottomMarginPx = 24;
    // Bottom-right corner bar -> expands above and right-aligned (leftward).
    in.mode = vt::PreviewPosition::Bar;
    in.barVisible = true;
    in.barRect = {1740, 990, 1900, 1024};
    const auto br = vt::computePreviewOrigin(in);
    if (br.x != 1580 || br.y != 882)
      qFatal("Bottom-right bar preview placement wrong: (%d, %d)", br.x, br.y);
    // Top-left corner bar -> expands below and left-aligned (rightward).
    in.barRect = {16, 16, 176, 50};
    const auto tl = vt::computePreviewOrigin(in);
    if (tl.x != 16 || tl.y != 58)
      qFatal("Top-left bar preview placement wrong: (%d, %d)", tl.x, tl.y);
    // Hidden bar -> falls back to bottom-center.
    in.barVisible = false;
    const auto fb = vt::computePreviewOrigin(in);
    if (fb.x != 800 || fb.y != 916)
      qFatal("Hidden-bar fallback placement wrong: (%d, %d)", fb.x, fb.y);
    // Explicit bottom mode -> bottom-center regardless of bar position.
    in.mode = vt::PreviewPosition::Bottom;
    in.barVisible = true;
    const auto bm = vt::computePreviewOrigin(in);
    if (bm.x != 800 || bm.y != 916)
      qFatal("Bottom-center preview placement wrong: (%d, %d)", bm.x, bm.y);
    // Caret mode -> directly above anchor when space permits; flips below near top.
    in.mode = vt::PreviewPosition::Caret;
    in.targetAnchor = {500, 400, 502, 420, true};
    const auto above = vt::computePreviewOrigin(in);
    if (above.x != 500 || above.y != 292)
      qFatal("Caret above placement wrong: (%d, %d)", above.x, above.y);
    in.targetAnchor = {500, 40, 502, 60, true};
    const auto below = vt::computePreviewOrigin(in);
    if (below.x != 500 || below.y != 68)
      qFatal("Caret near-top flip placement wrong: (%d, %d)", below.x, below.y);
    // Caret mode without valid anchor -> falls back to bar placement.
    in.targetAnchor = {};
    const auto cfb = vt::computePreviewOrigin(in);
    if (cfb.x != 16 || cfb.y != 58)
      qFatal("Caret fallback to bar wrong: (%d, %d)", cfb.x, cfb.y);
  }
  hotkey->setText("Ctrl+Ctrl+F8");
  if (unified.saveAll() || VoiceConfig(voiceDir).root != initial)
    qFatal("Malformed hotkey overwrote settings");
  hotkey->setText(key);
#endif
  if (!unified.saveAll() ||
      !vt::togglePolishEnabled(voiceDir, true, problem) ||
      !vt::toggleWordBookEnabled(voiceDir, true, problem) ||
      !vt::switchActivePolishProfile(voiceDir, "b", problem) ||
      unified.saveAll())
    qFatal("Unified save, quick switch or stale write protection failed");
  const VoiceConfig saved(voiceDir);
  const auto general = saved.root["general"].toObject();
  const auto polish = saved.root["polish"].toObject();
  const auto book = saved.root["corrections"].toObject();
  const auto savedProfiles = polish["profiles"].toArray();
  const auto volc = saved.root["asr"].toObject()["volcengine"].toObject();
  if (!saved.error.isEmpty() || !polish["enabled"].toBool() ||
      !book["enabled"].toBool() || book["words"].toObject()["蓝图"] != "Blue" ||
      polish["active_profile"] != "b" || savedProfiles.size() != 2 ||
      savedProfiles[0].toObject()["thinking_budget"].toInt(-1) != 0 ||
      savedProfiles[1].toObject()["thinking_budget"].toInt() != 3072 ||
      savedProfiles[0].toObject()["api_key"] != "first" ||
      savedProfiles[1].toObject()["api_key"] != "second" ||
      general["hotkey"] != key ||
      general["audio_device"] != "Test microphone" ||
      !general["audio_pre_roll"].toBool() ||
      general["injection_mode"] != "clipboard" ||
      saved.root["ui"].toObject()["preview_position"] != "caret" ||
      !volc["ark_api_key"].toString().isEmpty() ||
      volc["plan_url"] != "wss://example.invalid" ||
      general["hotwords"].toArray() != QJsonArray{"VoiceType"})
    qFatal("Unified round-trip mixed sources or lost settings");
  const auto transfer = cfgRoot.filePath("config.json");
  SettingsDialog exporter(settings, voiceDir, fcitxIni, true);
  if (!exporter.exportConfig(transfer, problem))
    qFatal("Export failed");
  const auto destination = cfgRoot.filePath("target");
  SettingsDialog importer(settings, destination,
                          cfgRoot.filePath("missing.ini"), true);
  if (!importer.importConfig(transfer, problem) ||
      VoiceConfig(destination).root != saved.root)
    qFatal("Import changed the exported document");
  auto reject = [&] {
    SettingsDialog broken(settings, voiceDir, fcitxIni, false);
    if (VoiceConfig(voiceDir).error.isEmpty() || broken.saveAll() ||
        broken.importConfig(transfer, problem) ||
        vt::togglePolishEnabled(voiceDir, true, problem) ||
        vt::toggleWordBookEnabled(voiceDir, true, problem) ||
        vt::switchActivePolishProfile(voiceDir, "a", problem))
      qFatal("Unsafe or malformed single-file configuration was not rejected");
  };
  for (const auto *invalid :
       {"{", R"({"schema_version":2})",
        R"({"schema_version":1,"polish":{"enabled":"false"}})",
        R"({"schema_version":1,"corrections":{"words":{"a":2}}})"}) {
    seed(invalid);
    reject();
  }
  seed(QJsonDocument(initial).toJson());
#ifdef Q_OS_WIN
  std::string reason;
  if (!vt::verifyPrivateFile(transfer.toStdWString(), reason) ||
      !vt::verifyPrivateFile(file.toStdWString(), reason))
    qFatal("Export is not private");
  const auto junction = cfgRoot.filePath("junction");
  if (QProcess::execute("cmd.exe", {"/D", "/C", "mklink", "/J",
                                    QDir::toNativeSeparators(junction),
                                    QDir::toNativeSeparators(voiceDir)}) != 0 ||
      VoiceConfig(junction).error.isEmpty() ||
      vt::togglePolishEnabled(junction, true, problem) ||
      !RemoveDirectoryW(junction.toStdWString().c_str()))
    qFatal("Junction was not rejected");
  if (QProcess::execute("icacls.exe", {QDir::toNativeSeparators(file), "/grant",
                                       "*S-1-1-0:R"}) != 0)
    qFatal("Cannot create a nonprivate DACL");
  reject();
#else
  if (QFileInfo(transfer).permissions() &
          (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther |
           QFile::WriteOther) ||
      !QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner |
                                       QFile::ReadOther))
    qFatal("Unexpected export permissions");
  reject();
  if (!QFile::remove(file) || !QFile::link(transfer, file))
    qFatal("Cannot seed symlink");
  reject();
  savedIni.seek(0);
  QFile legacy(voiceDir + "/corrections.json");
  if (savedIni.readAll() != iniText.toUtf8() ||
      !legacy.open(QIODevice::ReadOnly) ||
      legacy.readAll() != R"({"enabled":true,"words":{"a":123}})" ||
      QFile::exists(voiceDir + "/polish.enabled"))
    qFatal("Single-file mode modified legacy data");
#endif

  qInfo(
      "PASS: dual-screen drag geometry, skin previews, layout, selection, "
      "reload, safe fallback and unified SettingsDialog round-trip");
}
