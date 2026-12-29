#pragma once
#include "config/voice_config.h"
#include "webdav_client.h"

class WebDavSync : public QObject {
  Q_OBJECT
public:
  enum Mode { Automatic, Manual, Force };
  explicit WebDavSync(QString dir);
  static QJsonObject settings(const QString &dir, QString &error);
  static QJsonObject state(const QString &dir, QString &error);
  std::function<bool()> canApply = [] { return true; };
  void sync(Mode mode = Automatic);
  void cancel();
  bool busy() const { return client_ != nullptr; }
signals:
  void finished(QString error, QString warning = {});
  void applied();

private:
  void attempt();
  void received(DavResult reply);
  void upload();
  void commit();
  void whenIdle(std::function<void()> action);
  bool current();
  void finish(QString error = {});
  QString dir_;
  WebDavClient *client_ = nullptr;
  quint64 syncGen_ = 0;
  Mode mode_ = Automatic;
  bool pending_ = false, retriedPut_ = false, retriedSave_ = false;
  QJsonObject settings_, state_, local_, merged_;
  std::optional<VoiceConfig> source_;
  QString warning_, stamp_;
  QByteArray condition_, etag_, body_;
};
