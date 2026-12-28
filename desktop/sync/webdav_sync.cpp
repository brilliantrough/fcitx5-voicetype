#include "webdav_sync.h"
#include "config/voice_config.h"
#include <QJsonDocument>
#include <QNetworkReply>
void WebDavSync::sync(const QUrl &url) {
  auto reply = network_.get(QNetworkRequest(url));
  connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
    reply->deleteLater();
    VoiceConfig source(dir_);
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() ==
        404) {
      QNetworkRequest req(url);
      req.setRawHeader("If-None-Match", "*");
      QJsonObject shared{
          {"context", source.root["general"].toObject()["context"]}};
      auto put = network_.put(
          req, QJsonDocument(QJsonObject{{"shared", shared}}).toJson());
      connect(put, &QNetworkReply::finished, this, [this, put] {
        put->deleteLater();
        emit finished(put->error() ? put->errorString() : QString{});
      });
      return;
    }
    auto next = source.root;
    auto general = next["general"].toObject();
    general["context"] = QJsonDocument::fromJson(reply->readAll())
                             .object()["shared"]
                             .toObject()["context"];
    next["general"] = general;
    QString error;
    if (!reply->error())
      source.save(next, error);
    emit finished(reply->error() ? reply->errorString() : error);
  });
}
