#pragma once
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <functional>

struct DavTarget {
  QUrl base;
  QStringList folders;
  QByteArray auth;
  QString key;
  static DavTarget parse(const QJsonObject &settings, QString &error);
  QUrl url(QString relative = {}) const;
};
struct DavResult {
  int status = 0;
  QByteArray body, etag;
  QString error;
};
class WebDavClient : public QObject {
public:
  using Done = std::function<void(DavResult)>;
  explicit WebDavClient(DavTarget target, QObject *parent = nullptr);
  void test(Done done);
  void ensureCollections(bool conflicts, Done done);
  void get(Done done);
  void put(QString path, QByteArray body, QByteArray condition, Done done);
  void cancel();
  static constexpr int limit = 4 * 1024 * 1024;

private:
  void request(QByteArray method, QUrl url, Done done, QByteArray body = {},
               QByteArray condition = {}, int redirects = 0);
  void create(QStringList paths, Done done);
  DavTarget target_;
  QNetworkAccessManager network_;
  QNetworkReply *active_ = nullptr;
};
