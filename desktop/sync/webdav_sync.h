#pragma once
#include <QNetworkAccessManager>

class WebDavSync : public QObject {
  Q_OBJECT
public:
  explicit WebDavSync(const QString &dir) : dir_(dir) {}
  void sync(const QUrl &url);
signals:
  void finished(QString error);

private:
  QString dir_;
  QNetworkAccessManager network_;
};
