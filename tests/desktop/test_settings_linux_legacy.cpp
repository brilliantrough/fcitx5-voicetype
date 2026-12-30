#include "config/quick_ops.h"
#include "settings/settings_dialog.h"
#include "test_env.h"
#include <QCheckBox>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
int main(int argc, char **argv) {
  TestEnv env(argc, argv);
  auto &settings = env.settings;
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
  // Switch to Anthropic instance (index 2), set its own key/model, and activate
  // it without clobbering VolcEngine.
  profileList->setCurrentRow(2);
  auto *keyEdit = dlg.findChild<QLineEdit *>("polishApiKey");
  auto *modelEdit = dlg.findChild<QLineEdit *>("polishModel");
  if (!keyEdit || !modelEdit)
    qFatal("Missing polish instance key/model editors");
  keyEdit->setText("ant-key-2");
  modelEdit->setText("claude-sonnet-4-5");
  auto *autoRetry = dlg.findChild<QCheckBox *>("polishAutoRetry");
  if (!autoRetry || autoRetry->isChecked())
    qFatal("Missing polishAutoRetry in legacy settings");
  autoRetry->setChecked(true);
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
      !arkDoc["auto_retry"].toBool() || profiles.size() != 3)
    qFatal(
        "ark.json did not persist active_profile, auto_retry and profiles");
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
    if (btn->text() == "清除") {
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
    if (btn->text() == "+ 新建") {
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
  if (!vt::switchActivePolishProfile(voiceDir, "volc_ark", helperErr))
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
      vt::readWordBookEnabled(voiceDir) != std::optional<bool>(false))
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
      vt::switchActivePolishProfile(symDir.path(), "volc_ark", helperErr))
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

  if (QFile::exists(voiceDir + "/webdav.json") ||
      QFile::exists(voiceDir + "/config.json"))
    qFatal("Unexpected migration");
  auto enable = [](SettingsDialog &d) {
    d.findChild<QCheckBox *>("syncEnabled")->setChecked(true);
    d.findChild<QLineEdit *>("syncUrl")->setText("https://127.0.0.1/");
  };
  auto fail = [&](SettingsDialog &d) {
    bool requested = false;
    QObject::connect(&d, &SettingsDialog::syncRequested, &d,
                     [&] { requested = true; });
    enable(d);
    if (d.saveAll() || requested || QFile::exists(voiceDir + "/config.json") ||
        QFile::exists(voiceDir + "/webdav.json"))
      qFatal("Unsafe legacy migration");
  };
  SettingsDialog damaged(settings, voiceDir, fcitxIni, true);
  fail(damaged);
  const auto bookPath = voiceDir + "/corrections.json";
  seedPrivateFile(bookPath, R"({"enabled":true,"words":{"test":"value"}})");
  SettingsDialog stale(settings, voiceDir, fcitxIni, true);
  seedPrivateFile(bookPath, R"({"enabled":false,"words":{}})");
  fail(stale);
  auto asrPath = voiceDir + "/asr.json";
  auto asrBytes = QJsonDocument(asrDoc).toJson();
  seedPrivateFile(asrPath, "{");
  SettingsDialog invalid(settings, voiceDir, fcitxIni, true);
  fail(invalid);
  seedPrivateFile(asrPath, asrBytes);
  if (!QFile::setPermissions(asrPath, QFile::ReadOwner | QFile::WriteOwner |
                                          QFile::ReadOther))
    qFatal("chmod");
  SettingsDialog weak(settings, voiceDir, fcitxIni, true);
  fail(weak);
  if (!QFile::remove(asrPath) || !QFile::link(bookPath, asrPath))
    qFatal("symlink");
  SettingsDialog linked(settings, voiceDir, fcitxIni, true);
  fail(linked);
  if (!QFile::remove(asrPath))
    qFatal("unlink");
  seedPrivateFile(asrPath, asrBytes);
  SettingsDialog raced(settings, voiceDir, fcitxIni, true);
  auto ini = QByteArray("AudioDevice=mic\n") + iniText.toUtf8();
  seedPrivateFile(fcitxIni, ini);
  fail(raced);
  const auto flag = voiceDir + "/polish.enabled";
  if (!QFile::link(bookPath, flag))
    qFatal("Cannot link polish flag");
  SettingsDialog linkedFlag(settings, voiceDir, fcitxIni, true);
  fail(linkedFlag);
  if (!QFile::remove(flag))
    qFatal("Cannot unlink polish flag");
  seedPrivateFile(flag, {});
  const auto readable = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup |
                        QFile::ReadOther;
  if (!QFile::setPermissions(flag, readable | QFile::WriteGroup) ||
      !QFile::setPermissions(fcitxIni, readable) ||
      !QFile::setPermissions(bookPath, readable))
    qFatal("Cannot seed legacy permissions");
  SettingsDialog upgrade(settings, voiceDir, fcitxIni, true);
  enable(upgrade);
  if (!upgrade.saveAll())
    qFatal("Migration failed");
  const auto doc = VoiceConfig(voiceDir).root;
  QFile backup(fcitxIni);
  if (!backup.open(QIODevice::ReadOnly) || backup.readAll() != ini ||
      doc["asr"].toObject()["volcengine"].toObject()["ark_api_key"] !=
          "ark-seed" ||
      doc["polish"].toObject()["profiles"].toArray().size() != 4 ||
      !doc["polish"].toObject()["enabled"].toBool() ||
      !doc["polish"].toObject()["auto_retry"].toBool() ||
      !QFile::exists(bookPath))
    qFatal("Migration lost legacy settings");
  seedPrivateFile(asrPath, "{");
  SettingsDialog disable(settings, voiceDir, fcitxIni, true);
  disable.findChild<QCheckBox *>("syncEnabled")->setChecked(false);
  if (!disable.saveAll() || !VoiceConfig(voiceDir).unified())
    qFatal("Disabling sync fell back to legacy");
  qInfo("PASS: legacy settings");
}
