#include "webdav_sync.h"
#include "config/secure_io.h"
#include "sync_model.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QJsonDocument>
#include <QTimer>

static QJsonObject readPrivate(QString path, QString version, QString &error) {
  bool exists;
  const auto bytes = readOwnerOnlyFile(path, exists, error);
  if (!exists)
    return {};
  const auto obj = QJsonDocument::fromJson(bytes).object();
  if (obj[version].toInt() != 1 || obj.contains("schema_version")) {
    error = QFileInfo(path).fileName() + " 格式或版本错误";
    return {};
  }
  return obj;
}
QJsonObject WebDavSync::settings(const QString &dir, QString &error) {
  auto s = readPrivate(QDir(dir).filePath("webdav.json"),
                       "webdav_schema_version", error);
  if (!s.isEmpty()) {
    for (auto k : {"enabled", "auto_sync", "allow_insecure_http"})
      if (!s.value(k).isBool())
        error = "WebDAV 开关格式错误";
    for (auto k : {"base_url", "remote_dir", "username", "password"})
      if (!s.value(k).isString())
        error = "WebDAV 账号格式错误";
  }
  return s;
}
QJsonObject WebDavSync::state(const QString &dir, QString &error) {
  return readPrivate(QDir(dir).filePath("sync_state.json"),
                     "sync_state_version", error);
}
WebDavSync::WebDavSync(QString dir) : dir_(QDir(dir).absolutePath() + "/") {}
void WebDavSync::cancel() {
  ++syncGen_;
  pending_ = false;
  if (client_) {
    client_->cancel();
    client_->deleteLater();
    client_ = nullptr;
  }
}
void WebDavSync::sync(Mode mode) {
  QString error;
  const auto s = settings(dir_, error);
  if (busy() && s == settings_ && error.isEmpty() && mode == Automatic) {
    pending_ = true;
    return;
  }
  cancel();
  if (!error.isEmpty() || !s["enabled"].toBool() ||
      (mode == Automatic && !s["auto_sync"].toBool()))
    return emit finished(error);
  auto target = DavTarget::parse(s, error);
  if (!error.isEmpty())
    return emit finished(error);
  state_ = state(dir_, error);
  if (!error.isEmpty())
    return emit finished(error);
  if (state_.value("target_key") != target.key)
    state_ = {{"sync_state_version", 1}, {"target_key", target.key}};
  if (state_.contains("base_payload") &&
      !SyncModel::valid(state_.value("base_payload").toObject()))
    return emit finished("同步基线已损坏，请检查 sync_state.json");
  mode_ = mode;
  settings_ = s;
  retriedPut_ = retriedSave_ = false;
  client_ = new WebDavClient(target, this);
  attempt();
}
static QString projectionKey(const QJsonObject &payload) {
  return QCryptographicHash::hash(
             QJsonDocument(payload).toJson(QJsonDocument::Compact),
             QCryptographicHash::Sha256)
      .toHex();
}
void WebDavSync::attempt() {
  source_.emplace(dir_);
  if (!source_->error.isEmpty())
    return finish(source_->error);
  if (source_->root.isEmpty())
    return finish("请先在设置中保存统一配置");
  local_ = SyncModel::project(source_->root);
  if (!SyncModel::valid(local_))
    return finish("本机配置无效，请检查润色实例和错词本");
  warning_.clear();
  // A quick switch changes config.json's mtime, but not the pending edit.
  auto key = projectionKey(local_);
  stamp_ = state_.value("local_updated_at").toString();
  if (state_.value("local_key") != key ||
      !QDateTime::fromString(stamp_, Qt::ISODateWithMs).isValid()) {
    stamp_ = QFileInfo(source_->path)
                 .lastModified()
                 .toUTC()
                 .toString(Qt::ISODateWithMs);
    state_["local_key"] = key;
    state_["local_updated_at"] = stamp_;
  }
  client_->get([this, gen = syncGen_](DavResult r) {
    if (gen != syncGen_)
      return;
    if (!r.error.isEmpty() && r.status != 404)
      return finish(r.error);
    whenIdle([this, r] { received(r); });
  });
}
void WebDavSync::whenIdle(std::function<void()> action) {
  if (canApply()) {
    if (current())
      action();
    return;
  }
  QTimer::singleShot(500, this, [this, gen = syncGen_, action] {
    if (gen == syncGen_)
      whenIdle(action);
  });
}
bool WebDavSync::current() {
  QString error;
  if (settings(dir_, error) != settings_ || !error.isEmpty()) {
    cancel();
    emit finished("同步设置已改变，已取消");
    return false;
  }
  VoiceConfig latest(dir_);
  if (!latest.error.isEmpty()) {
    finish(latest.error);
    return false;
  }
  if (latest.root == source_->root)
    return true;
  if (retriedSave_)
    finish("本机配置连续改变，请重试");
  else {
    retriedSave_ = true;
    attempt();
  }
  return false;
}
void WebDavSync::received(DavResult r) {
  const bool absent = r.status == 404;
  auto remote = QJsonDocument::fromJson(r.body).object();
  auto updated = remote.take("updated_at").toString();
  const auto time = QDateTime::fromString(updated, Qt::ISODateWithMs);
  if (!absent && (!time.isValid() || !SyncModel::valid(remote)))
    return finish("远端文档格式或版本错误，未覆盖配置");
  bool conflict = false;
  auto localTime = QDateTime::fromString(stamp_, Qt::ISODateWithMs);
  merged_ = absent
                ? local_
                : SyncModel::merge(state_.value("base_payload").toObject(),
                                   local_, remote, localTime > time, conflict);
  if (!SyncModel::valid(merged_))
    return finish("合并结果无效");
  etag_ = r.etag;
  condition_ = absent ? QByteArray("*") : etag_;
  body_.clear();
  if (merged_ != remote) {
    auto payload = merged_;
    payload["updated_at"] =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    body_ = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    if (body_.size() > WebDavClient::limit)
      return finish("同步配置超过 4 MiB");
  }
  if (!conflict)
    return upload();
  const auto bytes =
      QJsonDocument(QJsonObject{{"local", local_}, {"remote", remote}})
          .toJson(QJsonDocument::Compact);
  auto name =
      SyncModel::conflictName(bytes, localTime > time ? stamp_ : updated);
  QDir backups(dir_ + "conflicts");
  QString error;
  if (!ensureConflictDirectory(backups.path(), error) ||
      !writeOwnerOnlyFile(backups.filePath(name), bytes, error))
    return finish(error);
  auto files = backups.entryList({"sync-conflict-*.json"},
                                 QDir::Files | QDir::NoSymLinks, QDir::Time);
  files.removeAll(name);
  for (auto file : files.mid(19))
    if (!backups.remove(file))
      return finish("无法轮转冲突副本");
  warning_ = "检测到冲突，已保留双方副本";
  if (condition_.isEmpty() && mode_ != Force) {
    warning_ = "冲突副本仅保存在本机。";
    return upload();
  }
  auto backup = [this](DavResult result) {
    if (!result.error.isEmpty() && result.status != 412)
      warning_ = "冲突副本仅保存在本机，远端备份失败";
    whenIdle([this] { upload(); });
  };
  client_->ensureCollections(true, [this, backup, name, bytes](DavResult res) {
    if (!res.error.isEmpty())
      return backup(res);
    if (current())
      client_->put("conflicts/" + name, bytes, "*", backup);
  });
}
void WebDavSync::upload() {
  if (body_.isEmpty())
    return commit();
  if (condition_.isEmpty() && mode_ != Force) {
    const QString paused = "服务端未返回强 ETag，为防覆盖已暂停自动推送";
    warning_ = warning_.isEmpty() ? paused : warning_ + " " + paused;
    return commit();
  }
  auto put = [this](DavResult res) {
    if (!res.error.isEmpty())
      return finish(res.error);
    if (!current())
      return;
    client_->put("voicetype-sync.json", body_, condition_, [this](DavResult r) {
      if (r.status == 412) {
        if (retriedPut_)
          return finish("远端连续发生并发修改，请重试 (412)");
        retriedPut_ = true;
        return attempt();
      }
      if (!r.error.isEmpty())
        return finish(r.error);
      etag_ = r.etag;
      whenIdle([this] { commit(); });
    });
  };
  if (condition_ == "*")
    client_->ensureCollections(false, put);
  else
    put({});
}
void WebDavSync::commit() {
  QString error;
  auto next = SyncModel::apply(source_->root, merged_);
  if (next != source_->root) {
    if (!source_->save(next, error)) {
      if (current())
        finish(error);
      return;
    }
    emit applied();
  }
  if (body_.isEmpty() || !condition_.isEmpty() || mode_ == Force) {
    state_["base_payload"] = merged_;
    state_["last_etag"] = QString::fromLatin1(etag_);
    state_["local_key"] = projectionKey(SyncModel::project(next));
    state_["last_sync_at"] =
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
  }
  finish();
}
void WebDavSync::finish(QString error) {
  state_["last_error"] = error;
  state_["last_status"] =
      error.isEmpty() ? (warning_.isEmpty() ? QString("已同步") : warning_)
                      : error;
  QString failure;
  if (!writeOwnerOnlyFile(dir_ + "sync_state.json",
                          QJsonDocument(state_).toJson(), failure))
    error = failure;
  const QString warning = error.isEmpty() ? warning_ : QString();
  bool repeat = pending_ && error.isEmpty();
  cancel();
  if (repeat)
    sync();
  else
    emit finished(error, warning);
}
