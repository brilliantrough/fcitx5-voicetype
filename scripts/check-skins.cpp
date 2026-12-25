#include "../barposition.h"
#include "../settingsdialog.h"
#include "../skinpicker.h"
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
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>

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
  qputenv("QT_QPA_PLATFORM",
          "offscreen:configfile=" + outputs.fileName().toUtf8());
  QApplication app(argc, argv);
  const auto ini = dir.filePath("settings.ini");
  QSettings settings(ini, QSettings::IniFormat);
  settings.setValue("position", QPoint(7, 9));
  SkinPicker picker(settings, dir.path());
  auto *list = picker.findChild<QListWidget *>();
  const auto builtins = QDir(":/themes").entryList({"*.json"});
  if (!list || builtins.size() < 3 || list->count() != builtins.size() ||
      list->currentItem()->data(Qt::UserRole) != "builtin/classic.json")
    qFatal("Missing or invalid built-in skin");

  BarView view;
  view.mode = "idle";
  view.profileLabel = QStringLiteral("火山方舟");
  const auto classic = picker.current().layout(view);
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
  const auto path = dir.filePath("classic.json");
  auto save = [&] {
    QFile file(path);
    const auto data = QJsonDocument(skin).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
      qFatal("Cannot write synthetic skin");
    file.close();
    picker.reload();
  };
  save();
  if (list->count() != builtins.size() + 1)
    qFatal("New skin not discovered");
  list->itemClicked(list->item(builtins.size()));
  settings.sync();
  QSettings restored(ini, QSettings::IniFormat);
  SkinPicker restarted(restored, dir.path());
  view.notice = "已纠错";
  auto idle = restarted.current().layout(view);
  if (idle.mic.width() != 40 || idle.polish.width() != 37 ||
      restored.value("position").toPoint() != QPoint(7, 9) ||
      !idle.polish.contains(15, 22) ||
      idle.notice.left() != idle.mic.right() + 1)
    qFatal("Selection, position or notice geometry not preserved");
  view.mode = "recording";
  if (!picker.current().layout(view).cancel.contains(18, 22))
    qFatal("Cancel target did not move with the skin");
  skin["height"] = 50;
  save();
  if (picker.current().height != 50)
    qFatal("Reload ignored the selected skin");
  skin["busy"] = "mic label";
  save();
  if (picker.current().height != classic.size.height() ||
      list->count() != builtins.size())
    qFatal("A missing cancel control must trigger fallback");

  // Exercise unified SettingsDialog round-trip (Fcitx INI + asr.json + ark.json + 0600 perms).
  if (SettingsDialog::normalizePolishEndpoint("openai_chat", "https://api.example/v1/") !=
          "https://api.example/v1/chat/completions" ||
      SettingsDialog::normalizePolishEndpoint("anthropic_messages", "https://claude.example") !=
          "https://claude.example/v1/messages")
    qFatal("Unexpected polish endpoint normalization");

  QTemporaryDir cfgRoot;
  if (!cfgRoot.isValid())
    qFatal("Cannot create isolated config directory");
  const QString voiceDir = cfgRoot.filePath("VoiceType");
  const QString fcitxIni = cfgRoot.filePath("fcitx5/conf/voicetype.conf");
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
  // Switch to Anthropic instance (index 2), set its own key/model, and activate it without clobbering VolcEngine.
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
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)) != 0)
    qFatal("ark.json must stay 0600");
  const auto arkDoc = QJsonDocument::fromJson(savedArk.readAll()).object();
  const auto profiles = arkDoc["profiles"].toArray();
  if (arkDoc["active_profile"].toString() != "anthropic_messages" ||
      profiles.size() != 3)
    qFatal("ark.json did not persist active_profile and multi-instance profiles");
  const auto volcObj = profiles.at(0).toObject();
  const auto antObj = profiles.at(2).toObject();
  if (volcObj["api_key"].toString() != "old-key" ||
      volcObj["model"].toString() != "doubao-seed" ||
      antObj["api_key"].toString() != "ant-key-2" ||
      antObj["model"].toString() != "claude-sonnet-4-5")
    qFatal("Multi-instance save lost or clobbered per-provider credentials");

  // Reopen multi-profile ark.json, test ComparePage clear, quick-menu helpers, and adding a 4th profile.
  RecentComparison sample{"润色完成 · 0.88 秒", "识别蓝图原文", "润色后上屏文字"};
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
  if (!profileList2 || profileList2->count() != 3 || profileList2->currentRow() != 2)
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
      QJsonDocument::fromJson(savedArk2.readAll()).object()["profiles"].toArray().size() != 4)
    qFatal("Second multi-instance save did not persist all 4 profiles");

  // Exercise quick-menu helpers: switch active polish profile, toggle wordbook preserving words + 0600, and reject invalid/symlink inputs.
  QString helperErr;
  if (SettingsDialog::switchActivePolishProfile(voiceDir, "", helperErr))
    qFatal("Empty profileId must be rejected");
  if (!SettingsDialog::switchActivePolishProfile(voiceDir, "volc_ark", helperErr))
    qFatal("switchActivePolishProfile failed");
  if ((QFileInfo(voiceDir + "/ark.json").permissions() &
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)) != 0)
    qFatal("switchActivePolishProfile must preserve 0600");
  const auto quickList = SettingsDialog::readQuickProfiles(voiceDir);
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
  if (!SettingsDialog::toggleWordBookEnabled(voiceDir, false, helperErr) ||
      SettingsDialog::readWordBookEnabled(voiceDir) != std::optional<bool>(false))
    qFatal("toggleWordBookEnabled failed");
  {
    QFile wb(voiceDir + "/corrections.json");
    if (!wb.open(QIODevice::ReadOnly))
      qFatal("Cannot read toggled corrections.json");
    if ((QFileInfo(wb).permissions() &
         (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)) != 0)
      qFatal("toggleWordBookEnabled must preserve 0600");
    const auto wbObj = QJsonDocument::fromJson(wb.readAll()).object();
    if (wbObj["words"].toObject()["蓝图"].toString() != "Blue")
      qFatal("toggleWordBookEnabled lost existing wordbook entries");
  }
  // Corrupted non-string wordbook value must be rejected without overwrite.
  {
    QFile wb(voiceDir + "/corrections.json");
    if (!wb.open(QIODevice::WriteOnly))
      qFatal("Cannot write corrupted corrections.json");
    wb.write(R"({"enabled":true,"words":{"a":123}})");
  }
  if (SettingsDialog::readWordBookEnabled(voiceDir).has_value() ||
      SettingsDialog::toggleWordBookEnabled(voiceDir, false, helperErr))
    qFatal("Corrupted wordbook must be rejected");
  // Symlink ark.json must be rejected.
  QTemporaryDir symDir;
  if (!symDir.isValid())
    qFatal("Cannot create symlink test dir");
  if (!QFile::link(voiceDir + "/ark.json", symDir.filePath("ark.json")) ||
      !SettingsDialog::readQuickProfiles(symDir.path()).isEmpty() ||
      SettingsDialog::switchActivePolishProfile(symDir.path(), "volc_ark", helperErr))
    qFatal("Symlink ark.json must be rejected");

  QFile savedAsr(voiceDir + "/asr.json");
  if (!savedAsr.open(QIODevice::ReadOnly))
    qFatal("Missing saved asr.json");
  if ((QFileInfo(savedAsr).permissions() &
       (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther)) != 0)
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

  qInfo(
      "PASS: dual-screen drag geometry, skin previews, layout, selection, "
      "reload, safe fallback and unified SettingsDialog round-trip");
}
