#include "config/secure_io.h"
#include "sync/sync_model.h"
#include "sync/webdav_sync.h"
#include <QCoreApplication>
#ifndef Q_OS_WIN
#include "linux/bar/standalone_settings.h"
#include "test_env.h"
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#endif
#include "config/quick_ops.h"
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x))                                                                  \
      qFatal("line %d: %s", __LINE__, #x);                                     \
  } while (false)
using Obj = QJsonObject;
using Arr = QJsonArray;
static Obj shared(const Obj &o) { return o["shared"].toObject(); }
static Obj change(Obj obj, QString key, QJsonValue v) {
  obj[key] = v;
  return obj;
}
static Obj set(Obj doc, QString key, QJsonValue v) {
  return change(doc, "shared", change(shared(doc), key, v));
}
static void model() {
  using namespace SyncModel;
  Obj root{{"general", Obj{{"audio_device", "secret"},
                           {"hotwords", Arr{"keep", "removed"}}}},
           {"polish", Obj{{"enabled", true}, {"active_profile", "secret"}}},
           {"ui", Obj{{"skin", "secret"}, {"settings_theme", "secret"}}},
           {"asr", Obj{{"provider", "secret"},
                       {"local_onnx", Obj{{"model_dir", "secret"},
                                          {"device", "secret"},
                                          {"threads", 7},
                                          {"architecture", "a"}}}}}};
  const auto base = project(root);
  CHECK(!QJsonDocument(base).toJson().contains("secret") && valid(base));
  auto left = Obj{{"id", "custom-1"},
                  {"base_url", "left"},
                  {"api_key", "a"},
                  {"model", "m"}};
  auto right = Obj{{"id", "custom-1"}, {"base_url", "right"}, {"api_key", "b"}};
  const auto lp = set(base, "polish_profiles", Arr{left}),
             rp = set(base, "polish_profiles", Arr{right});
  bool conflict;
  CHECK(merge(base, lp, rp, true, conflict) == lp && conflict);
  CHECK(merge(base, lp, rp, false, conflict) == rp && conflict);
  CHECK(!valid(set(base, "polish_profiles", Arr{left, left})) &&
        !valid(set(base, "polish_profiles", Arr{Obj{}})));
  auto local = set(
      lp, "asr",
      Obj{{"volcengine", Obj{{"speech_url", "one"}, {"speech_api_key", "a"}}}});
  auto remote = set(
      rp, "asr",
      Obj{{"volcengine", Obj{{"speech_url", "two"}, {"speech_api_key", "b"}}},
          {"iflytek", Obj{{"app_id", "xf"}}}});
  remote = set(remote, "corrections_words", Obj{{"Foo", "bar"}});
  local = set(local, "corrections_words", Obj{{"foo", "baz"}});
  remote["platforms"] =
      Obj{{"windows", Obj{{"hotkey", "F8"}}}, {"linux", Obj{{"future", true}}}};
  remote["extension"] = 123;
  remote = set(remote, "hotwords", Arr{"keep", "removed", "other"});
  local = set(local, "hotwords", Arr{"keep", "mine"});
  auto blank =
      set(base, "asr", Obj{{"volcengine", Obj{{"speech_api_key", ""}}}});
  CHECK(shared(merge({}, blank, remote, true, conflict))["asr"]
            .toObject()["volcengine"] ==
        shared(remote)["asr"].toObject()["volcengine"]);
  CHECK(shared(merge(remote, blank, remote, true, conflict))["asr"]
            .toObject()["volcengine"] ==
        shared(blank)["asr"].toObject()["volcengine"]);
  auto configured = change(left, "id", "volc_ark");
  auto starter = set(base, "polish_profiles",
                     Arr{Obj{{"id", "volc_ark"}, {"api_key", ""}}});
  auto complete = set(base, "polish_profiles", Arr{configured});
  CHECK(merge({}, starter, complete, true, conflict) == complete && !conflict);
  CHECK(merge({}, complete, starter, false, conflict) == complete && !conflict);
  CHECK(merge(complete, starter, complete, true, conflict) == starter &&
        !conflict);
  auto merged = merge(base, local, remote, true, conflict);
  auto result = shared(merged);
  CHECK(conflict && valid(merged) &&
        merged["platforms"] == remote["platforms"] &&
        merged["extension"] == 123);
  CHECK(result["asr"].toObject()["volcengine"] ==
        shared(local)["asr"].toObject()["volcengine"]);
  CHECK(result["asr"].toObject()["iflytek"].toObject()["app_id"] == "xf");
  CHECK(result["corrections_words"] == shared(local)["corrections_words"]);
  CHECK(result["hotwords"].toArray() == Arr({"keep", "other", "mine"}));
  CHECK(
      !valid(set(base, "corrections_words", Obj{{"Foo", "a"}, {"foo", "b"}})));
  CHECK(!valid(set(base, "corrections_words", Obj{{"!", "b"}})) &&
        !valid(set(base, "corrections_words", Obj{{"a", "a"}})));
  auto installed = SyncModel::apply(
      root, set(base, "polish_profiles", Arr{Obj{{"id", "blank"}}, left}));
  CHECK(installed["polish"].toObject()["active_profile"] == "custom-1" &&
        installed["polish"].toObject()["enabled"].toBool());
  CHECK(installed["asr"] == root["asr"] &&
        installed["general"].toObject()["audio_device"] == "secret");
  CHECK(!SyncModel::apply(root, base)["polish"].toObject()["enabled"].toBool());
  CHECK(conflictName("a", "2025-01-01T00:00:00Z") !=
        conflictName("b", "2025-01-01T00:00:00Z"));
#ifdef Q_OS_WIN
  const auto defaults =
      change(base, "platforms",
             Obj{{"windows", Obj{{"hotkey", "F8"},
                                 {"injection_mode", "unicode"},
                                 {"audio_pre_roll", false},
                                 {"preview_position", "bar"}}}});
  const auto custom =
      change(base, "platforms",
             Obj{{"windows", Obj{{"hotkey", "F9"},
                                 {"injection_mode", "clipboard"},
                                 {"audio_pre_roll", true},
                                 {"preview_position", "caret"}}}});
  CHECK(merge({}, defaults, custom, true, conflict) == custom && !conflict);
  CHECK(merge({}, custom, defaults, false, conflict) == custom && !conflict);
  const auto other =
      change(base, "platforms", Obj{{"windows", Obj{{"hotkey", "F10"}}}});
  CHECK(merge({}, custom, other, true, conflict) == custom && conflict);
  CHECK(merge(custom, defaults, custom, false, conflict) == defaults &&
        !conflict);
  CHECK(merge(custom, custom, defaults, true, conflict) == defaults &&
        !conflict);
  for (auto key : {"hotkey", "injection_mode", "preview_position"})
    CHECK(
        !valid(change(base, "platforms", Obj{{"windows", Obj{{key, "???"}}}})));
#endif
}
struct Mock : QTcpServer {
  QByteArray data, tag = "\"0\"", redirect;
  int gets = 0, puts = 0, copies = 0, prop = 207, mk = 201, options = 0,
      failures = 0, code = 0, requests = 0;
  bool force = false, stall = false;
  std::function<void()> onGet, onCreate;
  Mock() {
    CHECK(listen(QHostAddress::LocalHost));
    connect(this, &QTcpServer::newConnection, this, [this] {
      auto s = nextPendingConnection();
      connect(s, &QTcpSocket::readyRead, s,
              [this, s, buf = QByteArray{}]() mutable {
                buf += s->readAll();
                auto end = buf.indexOf("\r\n\r\n");
                if (end < 0)
                  return;
                auto h = buf.left(end).toLower(), body = buf.mid(end + 4);
                for (auto line : h.split('\n'))
                  if (line.startsWith("content-length:") &&
                      line.mid(15).trimmed().toInt() > body.size())
                    return;
                ++requests;
                CHECK(h.contains("authorization: basic "));
                CHECK(h.contains("accept-encoding: identity"));
                int status = 200;
                QByteArray out, extra;
                if (h.startsWith("propfind ")) {
                  CHECK(h.contains("depth: 0"));
                  status = prop;
                } else if (h.startsWith("options "))
                  ++options;
                else if (h.startsWith("mkcol ")) {
                  CHECK(h.contains("/ http"));
                  status = mk;
                  if (onCreate)
                    std::exchange(onCreate, {})();
                } else if (h.startsWith("put ")) {
                  if (h.contains("/conflicts/")) {
                    CHECK(h.contains("if-none-match: *"));
                    ++copies;
                    status = 412;
                  } else {
                    ++puts;
                    if (!data.isEmpty() && h.contains("if-none-match: *"))
                      ++failures;
                    else if (data.isEmpty())
                      CHECK(h.contains("if-none-match: *"));
                    else if (force)
                      CHECK(!h.contains("if-match:"));
                    else
                      CHECK(h.contains("if-match: " + tag));
                    if (failures > 0) {
                      --failures;
                      status = 412;
                    } else {
                      data = body;
                      tag = "\"" + QByteArray::number(puts) + "\"";
                      status = 201;
                    }
                  }
                } else {
                  CHECK(h.startsWith("get "));
                  ++gets;
                  if (stall)
                    return;
                  if (onGet)
                    std::exchange(onGet, {})();
                  if (!redirect.isEmpty()) {
                    extra = "Location: " + redirect + "\r\n";
                    status = 302;
                  } else if (code)
                    status = code;
                  else if (data.isEmpty())
                    status = 404;
                  else
                    out = data;
                }
                if (!tag.isEmpty())
                  extra += "ETag: " + tag + "\r\n";
                s->write("HTTP/1.1 " + QByteArray::number(status) +
                         " Test\r\n" + extra +
                         "Connection: close\r\nContent-Length: " +
                         QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
              });
    });
  }
  Obj config() const {
    return {{"webdav_schema_version", 1},
            {"base_url", QString("http://127.0.0.1:%1").arg(serverPort())},
            {"enabled", true},
            {"auto_sync", true},
            {"remote_dir", "/VoiceType"},
            {"username", "test"},
            {"password", ""},
            {"allow_insecure_http", true}};
  }
};
static void write(QString path, Obj o) {
  QString error;
  CHECK(writeOwnerOnlyFile(path, QJsonDocument(o).toJson(), error));
}
static QString run(WebDavSync &sync,
                   WebDavSync::Mode mode = WebDavSync::Automatic,
                   QString *warningOut = nullptr) {
  QEventLoop loop;
  QString result;
  if (warningOut)
    warningOut->clear();
  bool finished = false;
  QObject::connect(&sync, &WebDavSync::finished, &loop,
                   [&](QString e, QString w) {
                     result = e;
                     if (warningOut)
                       *warningOut = w;
                     finished = true;
                     loop.quit();
                   });
  QTimer::singleShot(20000, &loop, [] { qFatal("timeout"); });
  sync.sync(mode);
  if (!finished)
    loop.exec();
  return result;
}
static void edit(QString dir, QString key, QJsonValue v) {
  VoiceConfig src(dir);
  QString error;
  auto next = src.root;
  next["general"] = change(next["general"].toObject(), key, v);
  CHECK(src.save(next, error));
}
static void protocol() {
  Mock m, other;
  QString error;
  auto s = m.config();
  auto t = DavTarget::parse(s, error);
  CHECK(error.isEmpty());
  for (auto url :
       {"http://example.org", "ftp://127.0.0.1", "https://a:b@127.0.0.1"})
    CHECK(DavTarget::parse(change(s, "base_url", url), error).key.isEmpty());
  CHECK(DavTarget::parse(change(s, "allow_insecure_http", false), error)
            .key.isEmpty());
  CHECK(DavTarget::parse(change(s, "remote_dir", "/%2e%2e/a"), error)
            .key.isEmpty());
#ifdef VOICETYPE_FIXTURE
  CHECK(DavTarget::parse(change(s, "base_url", "https://example.org"), error)
            .key.isEmpty());
#else
  CHECK(!DavTarget::parse(change(s, "base_url", "http://192.168.1.1"), error)
             .key.isEmpty());
#endif
  WebDavClient client(t);
  QEventLoop loop;
  auto ok = [&](DavResult r) {
    CHECK(r.error.isEmpty());
    loop.quit();
  };
  m.prop = 405;
  client.test(ok);
  loop.exec();
  CHECK(m.options == 1);
  m.prop = 207;
  for (int status : {201, 405, 409, 403, 301}) {
    m.mk = status;
    client.ensureCollections(false, ok);
    loop.exec();
  }
  QTemporaryDir a, b;
  WebDavSync one(a.path()), two(b.path());
  for (auto dir : {a.path(), b.path()}) {
    write(dir + "/webdav.json", s);
    write(dir + "/config.json", {{"schema_version", 1}});
  }
  edit(a.path(), "context", "hello");
  CHECK(run(one).isEmpty() && m.puts == 1);
  int probes = 0, applied = 0;
  two.canApply = [&] { return ++probes > 1; };
  QObject::connect(&two, &WebDavSync::applied, [&] {
    CHECK(probes > 1);
    ++applied;
  });
  CHECK(run(two).isEmpty() && applied == 1);
  CHECK(VoiceConfig(b.path()).root["general"].toObject()["context"] == "hello");
  CHECK(run(one).isEmpty() && m.puts == 1);
  edit(b.path(), "hotwords", Arr{"other"});
  m.failures = 1;
  int gets = m.gets;
  CHECK(run(two).isEmpty() && m.gets == gets + 2);
  m.onGet = [&] { edit(a.path(), "audio_device", "local"); };
  gets = m.gets;
  CHECK(run(one).isEmpty() && m.gets == gets + 2);
  auto g = VoiceConfig(a.path()).root["general"].toObject();
  CHECK(g["audio_device"] == "local" &&
        g["hotwords"].toArray() == Arr{"other"});
  auto before = WebDavSync::state(a.path(), error);
  m.failures = 2;
  gets = m.gets;
  edit(a.path(), "context", "new");
  CHECK(run(one).contains("412") && m.gets == gets + 2);
  CHECK(WebDavSync::state(a.path(), error)["base_payload"] ==
        before["base_payload"]);
  int puts = m.puts;
  QString warning;
  m.tag = "W/\"1\"";
  CHECK(run(one, WebDavSync::Automatic, &warning).isEmpty() && m.puts == puts &&
        warning.contains("强 ETag") &&
        WebDavSync::state(a.path(), error)["base_payload"] ==
            before["base_payload"]);
  m.tag.clear();
  CHECK(run(one, WebDavSync::Automatic, &warning).isEmpty() && m.puts == puts &&
        warning.contains("强 ETag") &&
        WebDavSync::state(a.path(), error)["base_payload"] ==
            before["base_payload"]);
  m.force = true;
  CHECK(run(one, WebDavSync::Force, &warning).isEmpty() && m.puts == puts + 1 &&
        warning.isEmpty());
  m.force = false;
  // Converged read with a weak ETag must not report a false paused-push warning.
  const auto savedTag = m.tag;
  m.tag = "W/\"2\"";
  CHECK(run(one, WebDavSync::Automatic, &warning).isEmpty() &&
        m.puts == puts + 1 && warning.isEmpty() &&
        WebDavSync::state(a.path(), error)["last_status"] == "已同步");
  m.tag = savedTag;
  QDir backups(b.filePath("conflicts"));
  CHECK(ensureConflictDirectory(backups.path(), error));
  for (int i = 0; i < 20; ++i) {
    auto name = backups.filePath(QString("sync-conflict-%1.json").arg(i));
    write(name, {});
    QFile file(name);
    CHECK(file.open(QIODevice::ReadWrite) &&
          file.setFileTime(QDateTime::currentDateTimeUtc().addDays(1),
                           QFile::FileModificationTime));
  }
  edit(b.path(), "context", "different");
  m.code = 401;
  CHECK(run(two).contains("401"));
  auto pending = WebDavSync::state(b.path(), error);
  pending["local_updated_at"] = "2020-01-01T00:00:00Z";
  write(b.filePath("sync_state.json"), pending);
  CHECK(vt::toggleWordBookEnabled(b.path(), true, error));
  m.code = 0;
  auto latest = QJsonDocument::fromJson(m.data).object();
  latest["updated_at"] = "2021-01-01T00:00:00Z";
  m.data = QJsonDocument(latest).toJson();
  CHECK(run(two).isEmpty() && m.copies == 1);
  CHECK(VoiceConfig(b.path()).root["general"].toObject()["context"] == "new");
  CHECK(backups.entryList(QDir::Files).size() == 20);
  bool exists;
  auto names =
      backups.entryList({"sync-conflict-20210101-000000-*.json"}, QDir::Files);
  CHECK(names.size() == 1);
  auto doc =
      QJsonDocument::fromJson(
          readOwnerOnlyFile(backups.filePath(names.first()), exists, error))
          .object();
  CHECK(exists && error.isEmpty() &&
        shared(doc["local"].toObject())["context"] == "different" &&
        shared(doc["remote"].toObject())["context"] == "new");
  CHECK(run(one).isEmpty());
  puts = m.puts;
  CHECK(run(two).isEmpty() && m.puts == puts);
  m.redirect = other.config()["base_url"].toString().toUtf8();
  CHECK(run(one).contains("重定向") && !other.requests);
  m.redirect = "/loop";
  gets = m.gets;
  CHECK(run(one).contains("重定向") && m.gets == gets + 4);
  m.redirect.clear();
  m.code = 401;
  CHECK(run(one).contains("401"));
  m.code = 0;
  auto old = m.data;
  m.data = R"({"sync_schema_version":2})";
  CHECK(!run(one).isEmpty());
  m.data = QByteArray(WebDavClient::limit + 1, 'x');
  CHECK(run(one).contains("4 MiB"));
  m.data = old;
  m.onGet = [&] { write(a.filePath("webdav.json"), other.config()); };
  CHECK(!run(one).isEmpty());
  CHECK(run(one).isEmpty() && other.puts == 1 &&
        WebDavSync::state(a.path(), error)["target_key"] !=
            before["target_key"]);
  Mock race;
  for (auto dir : {a.path(), b.path()})
    write(dir + "/webdav.json", race.config());
  edit(a.path(), "hotwords", Arr{"left"});
  edit(b.path(), "hotwords", Arr{"right"});
  race.onCreate = [&] { CHECK(run(two).isEmpty()); };
  CHECK(run(one).isEmpty() && race.gets == 3 && race.puts == 3);
  CHECK(run(two).isEmpty() && run(one).isEmpty() && race.puts == 3);
  CHECK(VoiceConfig(b.path())
            .root["general"]
            .toObject()["hotwords"]
            .toArray()
            .size() == 2);
  gets = race.gets;
  race.onGet = [&] {
    one.sync();
    one.sync();
  };
  CHECK(run(one).isEmpty() && race.gets == gets + 2);
  {
    QEventLoop cancel;
    race.onGet = [&] {
      one.cancel();
      cancel.quit();
    };
    QTimer::singleShot(5000, &cancel, [] { qFatal("cancel timeout"); });
    one.sync();
    cancel.exec();
  }
  CHECK(!one.busy() && race.puts == 3);
  write(a.filePath("webdav.json"), other.config());
  other.stall = true;
  CHECK(run(one).contains("超时"));
}
int main(int argc, char **argv) {
#ifdef Q_OS_WIN
  QCoreApplication app(argc, argv);
#else
  TestEnv env(argc, argv);
  env.app.setQuitOnLastWindowClosed(false);
  Mock standalone;
  auto dir = env.dir.filePath("VoiceType");
  write(dir + "/config.json", {{"schema_version", 1}});
  const auto ini = env.dir.filePath("missing.ini");
  SettingsDialog setup(env.settings, dir, ini, false);
  CHECK(setup.saveAll());
  QFile file(dir + "/config.json");
  auto old = QDateTime::fromString("2020-01-01T00:00:00Z", Qt::ISODate);
  CHECK(file.open(QIODevice::ReadWrite) &&
        file.setFileTime(old, QFile::FileModificationTime));
  file.close();
  QTemporaryDir origin;
  Obj provider{{"speech_api_key", "configured"},
               {"speech_url", "wss://example.invalid"}};
  write(origin.filePath("config.json"),
        {{"schema_version", 1}, {"asr", Obj{{"volcengine", provider}}}});
  write(origin.filePath("webdav.json"), standalone.config());
  WebDavSync publisher(origin.path());
  CHECK(run(publisher).isEmpty());
  SettingsDialog dialog(env.settings, dir, ini, false);
  dialog.findChild<QCheckBox *>("syncEnabled")->setChecked(true);
  dialog.findChild<QCheckBox *>("syncHttp")->setChecked(true);
  dialog.findChild<QLineEdit *>("syncUrl")->setText(
      standalone.config()["base_url"].toString());
  WebDavSync sync(dir);
  QTimer::singleShot(0, &dialog, [&] {
    CHECK(dialog.saveAll());
    CHECK(QFileInfo(file).lastModified() == old);
    dialog.accept();
  });
  runStandaloneSettings(dialog, sync);
  CHECK(standalone.puts == 2 && !sync.busy());
  CHECK(run(publisher).isEmpty() && standalone.puts == 2);
  for (auto device : {dir, origin.path()})
    CHECK(VoiceConfig(device).root["asr"].toObject()["volcengine"] == provider);
  // Clicking "立即同步" must keep SettingsDialog open and show live feedback.
  {
    edit(origin.path(), "context", "from-cloud");
    CHECK(run(publisher).isEmpty());
    SettingsDialog live(env.settings, dir, ini, false);
    WebDavSync liveSync(dir);
    liveSync.canApply = [&] { return live.canApplySync(); };
    live.attachSync(liveSync);
    QPushButton *syncNow = nullptr;
    for (auto *btn : live.findChildren<QPushButton *>())
      if (btn->text() == "立即同步")
        syncNow = btn;
    auto *syncStatus = live.findChild<QLabel *>("syncStatus");
    auto *feedback = live.findChild<QLabel *>("feedbackLabel");
    CHECK(syncNow && syncStatus && feedback);
    QEventLoop done;
    QObject::connect(&liveSync, &WebDavSync::finished, &done,
                     &QEventLoop::quit);
    live.show();
    syncNow->click();
    CHECK(live.isVisible() && !syncNow->isEnabled() &&
          syncStatus->text().contains("正在同步"));
    if (liveSync.busy()) {
      QTimer::singleShot(5000, &done, &QEventLoop::quit);
      done.exec();
    }
    CHECK(live.isVisible() && live.result() == 0 && syncNow->isEnabled() &&
          syncStatus->text().contains("已同步") &&
          feedback->text() == "云同步已完成" &&
          VoiceConfig(dir).root["general"].toObject()["context"] ==
              "from-cloud" &&
          live.saveAll());
  }
#endif
  model();
  protocol();
  qInfo("PASS: WebDAV merge and loopback protocol");
}
