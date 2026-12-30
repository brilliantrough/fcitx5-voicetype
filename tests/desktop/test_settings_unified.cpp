#include "config/quick_ops.h"
#include "settings/settings_dialog.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#ifdef Q_OS_WIN
#include "config/secure_io.h"
#include "settings/platform_hooks.h"
#include "windows/win_hotkey_parse.h"
#include "windows/win_secfile.h"
#include <QProcess>
#include <windows.h>
#endif
#include "test_env.h"
int main(int argc, char **argv) {
  TestEnv env(argc, argv);
  auto &settings = env.settings;
  if (normalizePolishEndpoint("openai_chat", "https://api.example/v1/") !=
          "https://api.example/v1/chat/completions" ||
      normalizePolishEndpoint("anthropic_messages", "https://claude.example") !=
          "https://claude.example/v1/messages")
    qFatal("Unexpected polish endpoint normalization");

  {
    const auto trunc = RecentComparison::fromDelivery(
        "原文", "原文", "rejected:truncated", 1250);
    const auto corrEmpty = RecentComparison::fromDelivery(
        "识别蓝图", "识别Blue", "corrected:rejected:empty", 800);
    const auto ok =
        RecentComparison::fromDelivery("原文", "润色稿", "edited", 600);
    if (!trunc.polishFailed || !trunc.summary.contains("输出被截断") ||
        !corrEmpty.polishFailed ||
        !corrEmpty.summary.contains("已纠错 · 模型返回空内容") ||
        ok.polishFailed || !ok.summary.contains("润色完成"))
      qFatal("Unexpected RecentComparison delivery summary or polishFailed");
  }

  QTemporaryDir cfgRoot;
  if (!cfgRoot.isValid())
    qFatal("Cannot create isolated config directory");
  const QString voiceDir = cfgRoot.filePath("VoiceType");
  const QString fcitxIni = cfgRoot.filePath("fcitx5/conf/voicetype.conf");
#ifndef Q_OS_WIN
  QDir().mkpath(voiceDir);
  QDir().mkpath(QFileInfo(fcitxIni).absolutePath());
  const QByteArray iniBytes =
      "ArkApiKey=legacy\nHotwords=legacy\n[Hotkey]\n0=F9\n";
  seedPrivateFile(fcitxIni, iniBytes);
  seedPrivateFile(voiceDir + "/corrections.json",
                  R"({"enabled":true,"words":{"a":123}})");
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
  auto seed = [&](const QByteArray &bytes) { seedPrivateFile(file, bytes); };
  seed(QJsonDocument(initial).toJson());
  if (vt::readPolishEnabled(voiceDir) != std::optional<bool>(false) ||
      vt::readWordBookEnabled(voiceDir) != std::optional<bool>(false))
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

  unified.selectPage(SettingsDialog::SyncPage);
  bool warned = false;
  for (auto label : unified.findChildren<QLabel *>())
    warned |= label->text().contains("明文") && label->text().contains("密钥");
  if (navList->currentRow() != 6 || navList->currentItem()->icon().isNull() ||
      pageTitle->text() != "云同步" || !warned)
    qFatal("Missing sync page or plaintext warning");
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
  if (!validHotkey(QStringLiteral("Ctrl+\u3000Space")) ||
      validHotkey(QStringLiteral("Ctrl+Sp\u3000ace")))
    qFatal("Hotkey whitespace must be trimmed only at token boundaries");
  const auto parsed = vt::parseHotkey(key.toStdString());
  if (!parsed || parsed->modifiers != (MOD_CONTROL | MOD_ALT) ||
      parsed->key != VK_SPACE || !preRoll || !preRoll->isChecked() ||
      !injection || injection->currentData() != "clipboard" || !previewPos ||
      previewPos->currentData() != "caret" || !devices ||
      devices->currentText() != "Test microphone" || !hotkey ||
      hotkey->text() != key)
    qFatal("Missing Windows settings or wrong hotkey");
  hotkey->setText("Ctrl+Ctrl+F8");
  if (unified.saveAll() || VoiceConfig(voiceDir).root != initial)
    qFatal("Malformed hotkey overwrote settings");
  hotkey->setText(key);
#endif

#ifdef VOICETYPE_FIXTURE
  QPushButton *testPolishBtn = nullptr;
  for (auto *button : unified.findChildren<QPushButton *>())
    if (button->text() == "测试连接")
      testPolishBtn = button;
  if (!testPolishBtn || testPolishBtn->isEnabled())
    qFatal("Fixture must disable polish network probe");
#endif
  if (skins->item(0)->data(Qt::UserRole) != "builtin/classic.json")
    qFatal("Missing classic skin");
  skins->itemClicked(skins->item(0));
  if (VoiceConfig(voiceDir).root["ui"].toObject()["skin"] != "classic" ||
      !unified.saveAll())
    qFatal("Skin click left a stale snapshot");
  if (!unified.saveAll() || !vt::togglePolishEnabled(voiceDir, true, problem) ||
      !vt::toggleWordBookEnabled(voiceDir, true, problem) ||
      !vt::switchActivePolishProfile(voiceDir, "b", problem) ||
      unified.saveAll())
    qFatal("Unified save, quick switch or stale write protection failed");
  {
    SettingsDialog stayOpen(settings, voiceDir, fcitxIni, true);
    stayOpen.show();
    auto *autoRetry = stayOpen.findChild<QCheckBox *>("polishAutoRetry");
    if (!autoRetry || autoRetry->isChecked())
      qFatal("polishAutoRetry checkbox missing or unexpectedly enabled");
    autoRetry->setChecked(true);
    auto *saveBtn = stayOpen.findChild<QPushButton *>("primaryBtn");
    auto *feedback = stayOpen.findChild<QLabel *>("feedbackLabel");
    if (!saveBtn || !feedback)
      qFatal("Missing Save button or feedback label");
    saveBtn->click();
    if (!stayOpen.isVisible() || stayOpen.result() != 0 ||
        feedback->text() != "配置已保存")
      qFatal("Clicking Save unexpectedly closed SettingsDialog or hid feedback");
  }
  const VoiceConfig saved(voiceDir);
  const auto general = saved.root["general"].toObject();
  const auto polish = saved.root["polish"].toObject();
  const auto book = saved.root["corrections"].toObject();
  const auto savedProfiles = polish["profiles"].toArray();
  const auto volc = saved.root["asr"].toObject()["volcengine"].toObject();
  if (!saved.error.isEmpty() || !polish["enabled"].toBool() ||
      !polish["auto_retry"].toBool() || !book["enabled"].toBool() ||
      book["words"].toObject()["蓝图"] != "Blue" ||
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

  for (auto path :
       {file, voiceDir + "/webdav.json", voiceDir + "/sync_state.json",
        voiceDir + "/conflicts/nested/a.json"})
    if (exporter.exportConfig(path, problem))
      qFatal("Export overwrote private files");
  for (auto type :
       {"sync_state_version", "webdav_schema_version", "sync_schema_version"}) {
    auto privateDoc = saved.root;
    privateDoc[type] = 1;
    auto path = cfgRoot.filePath("private.json");
    seedPrivateFile(path, QJsonDocument(privateDoc).toJson());
    if (importer.importConfig(path, problem))
      qFatal("Imported private document");
  }
  SettingsDialog enabled(settings, destination, fcitxIni, true);
  enabled.findChild<QLineEdit *>("syncUrl")->setText("https://127.0.0.1/");
  enabled.findChild<QCheckBox *>("syncEnabled")->setChecked(true);
  int requests = 0;
  QObject::connect(&enabled, &SettingsDialog::syncRequested,
                   [&] { ++requests; });
  if (!enabled.saveAll() ||
      !WebDavSync::settings(destination, problem)["enabled"].toBool() ||
      !problem.isEmpty() ||
      !vt::togglePolishEnabled(destination, false, problem) || requests != 1 ||
      VoiceConfig(destination).root.contains("webdav_schema_version"))
    qFatal("Sync settings leaked or runtime switch requested upload");
  auto external = saved.root;
  external["general"] = QJsonObject{{"context", "external"}};
  seed(QJsonDocument(external).toJson());
  if (exporter.saveAll() || VoiceConfig(voiceDir).root != external)
    qFatal("External modification overwritten");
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
        R"({"schema_version":1,"polish":{"auto_retry":"true"}})",
        R"({"schema_version":1,"corrections":{"words":{"a":2}}})"}) {
    seed(invalid);
    reject();
  }
  // Exercise ComparePage one-click re-polish and explicit copy over loopback.
  {
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost))
      qFatal("Cannot bind loopback polish server");
    int reqCount = 0;
    QByteArray capturedBody;
    QByteArray capturedAuth;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
      auto *sock = server.nextPendingConnection();
      QObject::connect(sock, &QTcpSocket::readyRead, sock,
                       [&, sock, buf = QByteArray{}]() mutable {
                         buf += sock->readAll();
                         const int end = buf.indexOf("\r\n\r\n");
                         if (end < 0)
                           return;
                         const auto head = buf.left(end);
                         const auto body = buf.mid(end + 4);
                         int need = 0;
                         for (const auto &line : head.split('\n')) {
                           if (line.toLower().startsWith("content-length:"))
                             need = line.mid(15).trimmed().toInt();
                           if (line.toLower().startsWith("authorization:"))
                             capturedAuth = line.mid(14).trimmed();
                         }
                         if (body.size() < need)
                           return;
                         capturedBody = body;
                         ++reqCount;
                         QByteArray reply;
                         if (reqCount == 1) {
                           reply = QJsonDocument(QJsonObject{
                               {"choices",
                                QJsonArray{QJsonObject{
                                    {"finish_reason", "stop"},
                                    {"message",
                                     QJsonObject{
                                         {"content",
                                          "<think>ok</think>检查一下 Blue。\n第 2 点没问题。"}}}}}}})
                                       .toJson(QJsonDocument::Compact);
                         } else {
                           reply = QJsonDocument(QJsonObject{
                               {"choices",
                                QJsonArray{QJsonObject{
                                    {"finish_reason", "length"},
                                    {"message",
                                     QJsonObject{{"content", "截断"}}}}}}})
                                       .toJson(QJsonDocument::Compact);
                         }
                         sock->write(
                             "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                             "Connection: close\r\nContent-Length: " +
                             QByteArray::number(reply.size()) + "\r\n\r\n" +
                             reply);
                         sock->disconnectFromHost();
                       });
    });

    auto loopbackDoc = initial;
    loopbackDoc["corrections"] = QJsonObject{
        {"enabled", true}, {"words", QJsonObject{{"蓝图", "Blue"}}}};
    loopbackDoc["polish"] = QJsonObject{
        {"enabled", true},
        {"auto_retry", false},
        {"active_profile", "loop"},
        {"profiles",
         QJsonArray{QJsonObject{
             {"id", "loop"},
             {"name", "本地回路"},
             {"protocol", "openai_chat"},
             {"base_url",
              QString("http://127.0.0.1:%1/v1").arg(server.serverPort())},
             {"api_key", "loop-key"},
             {"model", "loop-model"},
             {"timeout_base_sec", 90},
             {"timeout_max_sec", 240}}}}};
    seed(QJsonDocument(loopbackDoc).toJson());

    const auto failed = RecentComparison::fromDelivery(
        "呃，检查一下蓝图", "呃，检查一下蓝图", "timeout", 15000);
    SettingsDialog cmpDlg(settings, voiceDir, fcitxIni, true, failed);
    cmpDlg.selectPage(SettingsDialog::ComparePage);
    auto *repolishBtn = cmpDlg.findChild<QPushButton *>("repolishBtn");
    auto *copyBtn = cmpDlg.findChild<QPushButton *>("copyResultBtn");
    auto *afterBox = cmpDlg.findChild<QPlainTextEdit *>("compareAfter");
    auto *feedback = cmpDlg.findChild<QLabel *>("feedbackLabel");
    if (!repolishBtn || !copyBtn || !afterBox || !feedback ||
        !repolishBtn->isEnabled())
      qFatal("Missing or disabled ComparePage re-polish controls");

    RecentComparison updated;
    QEventLoop loop;
    QObject::connect(&cmpDlg, &SettingsDialog::comparisonUpdated, &loop,
                     [&](const RecentComparison &r) {
                       updated = r;
                       loop.quit();
                     });
    QTimer::singleShot(5000, &loop, [] { qFatal("re-polish loopback timeout"); });
    repolishBtn->click();
    loop.exec();

    const auto reqObj = QJsonDocument::fromJson(capturedBody).object();
    const auto sysPrompt =
        reqObj["messages"].toArray().at(0).toObject()["content"].toString();
    if (reqCount != 1 || capturedAuth != "Bearer loop-key" ||
        !sysPrompt.contains("术语参考：VoiceType") ||
        !sysPrompt.contains("蓝图 → Blue") ||
        afterBox->toPlainText() != "检查一下 Blue。第 2 点没问题。" ||
        updated.committed != "检查一下 Blue。第 2 点没问题。" ||
        updated.polishFailed)
      qFatal("ComparePage re-polish request or result mismatch");

    copyBtn->click();
    if (QApplication::clipboard() &&
        QApplication::clipboard()->text() != "检查一下 Blue。第 2 点没问题。")
      qFatal("Copy button did not copy re-polished text");

    // Failed re-polish must keep existing result intact and show error feedback.
    QEventLoop failLoop;
    QTimer poll;
    poll.setInterval(15);
    QObject::connect(&poll, &QTimer::timeout, &failLoop, [&] {
      if (repolishBtn->isEnabled() && reqCount >= 2)
        failLoop.quit();
    });
    QTimer::singleShot(5000, &failLoop,
                       [] { qFatal("re-polish failure test timeout"); });
    repolishBtn->click();
    poll.start();
    failLoop.exec();
    if (afterBox->toPlainText() != "检查一下 Blue。第 2 点没问题。" ||
        !feedback->text().contains("截断"))
      qFatal("Failed re-polish clobbered text or hid truncation reason");
  }
  seed(QJsonDocument(initial).toJson());
#ifdef Q_OS_WIN
  std::string reason;
  if (!vt::verifyPrivateFile(transfer.toStdWString(), reason) ||
      !vt::verifyPrivateFile(file.toStdWString(), reason))
    qFatal("Export is not private");
  const auto conflicts = voiceDir + "/conflicts";
  if (!ensureConflictDirectory(conflicts, problem) ||
      QProcess::execute("icacls.exe", {QDir::toNativeSeparators(conflicts),
                                       "/grant", "*S-1-1-0:R"}) != 0 ||
      ensureConflictDirectory(conflicts, problem) || !QDir().rmdir(conflicts))
    qFatal("conflicts DACL not enforced");
  if (QProcess::execute("cmd.exe", {"/D", "/C", "mklink", "/J",
                                    QDir::toNativeSeparators(conflicts),
                                    QDir::toNativeSeparators(destination)}) !=
          0 ||
      ensureConflictDirectory(conflicts, problem) ||
      !RemoveDirectoryW(conflicts.toStdWString().c_str()))
    qFatal("conflicts junction not rejected");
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
  QFile savedIni(fcitxIni);
  QFile legacy(voiceDir + "/corrections.json");
  if (!savedIni.open(QIODevice::ReadOnly) || savedIni.readAll() != iniBytes ||
      !legacy.open(QIODevice::ReadOnly) ||
      legacy.readAll() != R"({"enabled":true,"words":{"a":123}})" ||
      QFile::exists(voiceDir + "/polish.enabled"))
    qFatal("Single-file mode modified legacy data");
#endif

  qInfo("PASS: unified settings");
}
