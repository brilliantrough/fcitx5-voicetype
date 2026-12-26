#include "win_bar.h"
#include "ui/ui_style.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <QNetworkProxyFactory>
#include <QScopeGuard>
#ifdef VOICETYPE_FIXTURE
#include "win_secfile.h"
#include <QRegularExpression>
extern "C" const unsigned char VT_OFFLINE_FIXTURE;
#endif

namespace {
#ifdef VOICETYPE_FIXTURE
const QString instance = "VoiceType.Win.Fixture";

// The supplied directory replaces LOCALAPPDATA, not the user's VoiceType
// folder.
QString fixtureRoot(const QCommandLineParser &args) {
  const auto root = QDir::cleanPath(args.value("config-dir"));
  const auto url =
      QRegularExpression(R"(^ws://127\.0\.0\.1:([1-9][0-9]{0,4})/?$)")
          .match(args.value("ws-url"));
  const auto native = QDir::toNativeSeparators(root).toStdWString();
  if (VT_OFFLINE_FIXTURE != 1 || !url.hasMatch() ||
      !url.captured(1).toUShort() || !QDir::isAbsolutePath(root) ||
      !QDir(root).exists() ||
      !QFileInfo(root).fileName().startsWith("vt-offline-") ||
      vt::hasReparsePoint(native) ||
      QFileInfo(root) == QFileInfo(qEnvironmentVariable("LOCALAPPDATA")) ||
      !SetEnvironmentVariableW(L"LOCALAPPDATA", native.c_str()) ||
      !SetEnvironmentVariableW(L"VT_ASR_PORT",
                               url.captured(1).toStdWString().c_str()))
    return {};
  VoiceConfig source(QDir(root).filePath("VoiceType"));
  QString problem;
  if (source.root.isEmpty() &&
      !source.save(
          QJsonObject{
              {"schema_version", 1},
              {"asr", QJsonObject{{"volcengine", QJsonObject{{"speech_api_key",
                                                              "fixture"}}}}}},
          problem))
    return {};
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                     root + "/prefs");
  return root;
}
#else
const QString instance = "VoiceType.Win";
#endif

void serve(QLocalSocket *client, vt::WinBar &bar) {
  client->setReadBufferSize(4096);
  QObject::connect(client, &QLocalSocket::disconnected, client,
                   &QObject::deleteLater);
  auto read = [client, &bar] {
    if (!client->canReadLine())
      return;
    const auto line = client->readLine().trimmed();
    if (line == "settings" || line == "show") {
      bar.wake(line == "settings");
      client->write("ok\n");
    }
#ifdef VOICETYPE_FIXTURE
    else {
      const auto request = QJsonDocument::fromJson(line).object();
      client->write(
          QJsonDocument(bar.control(request)).toJson(QJsonDocument::Compact) +
          '\n');
    }
#endif
    client->disconnectFromServer();
  };
  QObject::connect(client, &QLocalSocket::readyRead, &bar, read);
  QTimer::singleShot(3000, client, &QLocalSocket::abort);
  read();
}
} // namespace

int main(int argc, char **argv) {
  vt::configureHighDpi();
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  app.setOrganizationName("VoiceType");
  app.setApplicationName(instance);
  vt::applyAppFont(app);
  QNetworkProxyFactory::setUseSystemConfiguration(true);
  QCommandLineParser args;
  args.addOption({"settings", "打开设置"});
#ifdef VOICETYPE_FIXTURE
  args.addOption({"config-dir", "隔离目录 vt-offline-*", "path"});
  args.addOption({"ws-url", "本机 ASR 环回服务", "url"});
#endif
  if (!args.parse(app.arguments()) || !args.positionalArguments().isEmpty())
    return 2;
  const bool settings = args.isSet("settings");
  const auto name = ("Local\\" + instance).toStdWString();
  HANDLE mutex = CreateMutexW(nullptr, FALSE, name.c_str());
  const bool second = GetLastError() == ERROR_ALREADY_EXISTS;
  if (!mutex)
    return 3;
  const auto release = qScopeGuard([mutex] { CloseHandle(mutex); });
  if (second) {
    QLocalSocket client;
    client.connectToServer(instance);
    if (!client.waitForConnected(2000))
      return 4;
    client.write(settings ? "settings\n" : "show\n");
    if (client.bytesToWrite() && !client.waitForBytesWritten(2000))
      return 4;
    if (!client.canReadLine() && !client.waitForReadyRead(2000))
      return 4;
    return client.readLine() == "ok\n" ? 0 : 4;
  }
#ifdef VOICETYPE_FIXTURE
  const auto root = fixtureRoot(args);
#else
  const auto root = qEnvironmentVariable("LOCALAPPDATA");
#endif
  if (!QDir::isAbsolutePath(root))
    return 5;
  const auto dir = QDir(root).filePath("VoiceType");
  QLocalServer server;
  server.setSocketOptions(QLocalServer::UserAccessOption);
  if (!server.listen(instance))
    return 6;
  try {
    vt::WinBar bar(dir);
    QObject::connect(&server, &QLocalServer::newConnection, &bar, [&] {
      while (auto *client = server.nextPendingConnection())
        serve(client, bar);
    });
    bar.wake(false);
    if (settings)
      bar.wake(true);
    return app.exec();
  } catch (const std::exception &error) {
    QMessageBox::critical(nullptr, "VoiceType",
                          QString::fromUtf8(error.what()));
    return 7;
  }
}
