#include "webdav_client.h"
#include <QCryptographicHash>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

static bool localHost(const QString &host) {
  QHostAddress ip(host);
  return ip.isLoopback() || host == "localhost" || host.endsWith(".local") ||
         ip.isInSubnet(QHostAddress("10.0.0.0"), 8) ||
         ip.isInSubnet(QHostAddress("172.16.0.0"), 12) ||
         ip.isInSubnet(QHostAddress("192.168.0.0"), 16);
}
static bool unsafe(const QString &text) {
  static const QRegularExpression forbidden(R"([\\\p{Cc}])");
  return text.contains(forbidden) || text.split('/').contains("..");
}
DavTarget DavTarget::parse(const QJsonObject &s, QString &error) {
  error = "请检查 WebDAV 地址、远端目录和账号。HTTP 仅限显式允许的局域网地址";
  const auto raw = s["base_url"].toString(),
             folder = s["remote_dir"].toString("/VoiceType"),
             user = s["username"].toString();
  QUrl url(raw, QUrl::StrictMode);
  if (!url.isValid() || url.host().isEmpty() || url.authority().contains('@') ||
      url.hasQuery() || url.hasFragment() || unsafe(raw) ||
      unsafe(url.path()) || unsafe(folder) ||
      unsafe(QUrl::fromPercentEncoding(folder.toUtf8())) ||
      user.contains(':') ||
      !(url.scheme() == "https" ||
        (url.scheme() == "http" && s["allow_insecure_http"].toBool() &&
         localHost(url.host()))))
    return {};
#ifdef VOICETYPE_FIXTURE
  if (url.host() != "127.0.0.1" && url.host() != "::1") {
    error = "离线测试仅允许回环地址";
    return {};
  }
#endif
  if (url.port() == (url.scheme() == "https" ? 443 : 80))
    url.setPort(-1);
  auto path = url.path();
  while (path.endsWith('/'))
    path.chop(1);
  url.setPath(path + "/");
  auto parts = folder.split('/', Qt::SkipEmptyParts);
  parts.removeAll(".");
  DavTarget t{url,
              parts,
              "Basic " +
                  (user + ":" + s["password"].toString()).toUtf8().toBase64(),
              {}};
  auto identity =
      url.toEncoded() + '\0' + parts.join('/').toUtf8() + '\0' + user.toUtf8();
  t.key =
      QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
  error.clear();
  return t;
}
QUrl DavTarget::url(QString relative) const {
  auto u = base;
  u.setPath(base.path() +
            (folders.isEmpty() ? QString() : folders.join('/') + "/") +
            relative);
  return u;
}
WebDavClient::WebDavClient(DavTarget target, QObject *parent)
    : QObject(parent), target_(std::move(target)) {
  if (QHostAddress(target_.base.host()).isLoopback())
    network_.setProxy(QNetworkProxy::NoProxy);
}
void WebDavClient::cancel() {
  if (active_) {
    disconnect(active_, nullptr, this, nullptr);
    active_->abort();
    active_->deleteLater();
    active_ = nullptr;
  }
}
void WebDavClient::request(QByteArray method, QUrl url, Done done,
                           QByteArray body, QByteArray condition,
                           int redirects) {
  QNetworkRequest req(url);
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  req.setRawHeader("Authorization", target_.auth);
  // Request uncompressed bodies so reverse proxies (e.g. Nginx) do not weaken
  // strong ETags to W/"..." on gzip-compressed application/json responses.
  req.setRawHeader("Accept-Encoding", "identity");
  if (method == "PROPFIND")
    req.setRawHeader("Depth", "0");
  if (method == "PUT") {
    req.setRawHeader("Content-Type", "application/json");
    if (!condition.isEmpty())
      req.setRawHeader(condition == "*" ? "If-None-Match" : "If-Match",
                       condition);
  }
  auto reply = network_.sendCustomRequest(req, method, body);
  active_ = reply;
  reply->setReadBufferSize(limit + 1);
  connect(reply, &QNetworkReply::readyRead, this, [reply] {
    if (reply->bytesAvailable() > limit)
      reply->abort();
  });
  QTimer::singleShot(15000, reply, [reply] {
    if (!reply->isFinished())
      reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [=, this] {
    active_ = nullptr;
    reply->deleteLater();
    DavResult r;
    r.status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() == QNetworkReply::OperationCanceledError ||
        reply->bytesAvailable() > limit) {
      r.error = "WebDAV 请求超时或响应超过 4 MiB";
      r.status = 0;
    } else if (r.status >= 300 && r.status < 400 &&
               !(method == "MKCOL" && r.status == 301)) {
      auto location =
          reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
      auto dest = url.resolved(location);
      auto port = [](QUrl u) {
        return u.port(u.scheme() == "https" ? 443 : 80);
      };
      if (redirects >= 3 || location.isEmpty() || !dest.isValid() ||
          dest.authority().contains('@') || dest.scheme() != url.scheme() ||
          dest.host() != url.host() || port(dest) != port(url))
        r.error = "已阻止跨源或过多重定向";
      else
        return request(method, dest, done, body, condition, redirects + 1);
    } else if (reply->error() || r.status < 200 || r.status >= 300) {
      r.error = r.status == 401
                    ? QString("WebDAV 认证失败 (401)")
                    : QString("WebDAV 请求失败 (HTTP %1)").arg(r.status);
    } else {
      r.body = reply->readAll();
      auto tag = reply->rawHeader("ETag").trimmed();
      static const QRegularExpression strong(
          R"(^"[\x21\x23-\x7e\x80-\xff]*"$)");
      if (strong.match(QString::fromLatin1(tag)).hasMatch())
        r.etag = tag;
    }
    done(r);
  });
}
void WebDavClient::test(Done done) {
  request("PROPFIND", target_.base, [this, done](DavResult r) {
    if (r.status == 405 || r.status == 501)
      request("OPTIONS", target_.base, done);
    else
      done(r);
  });
}
void WebDavClient::ensureCollections(bool conflicts, Done done) {
  QStringList paths;
  QString path;
  for (auto part : target_.folders) {
    path += part + "/";
    paths.append(path);
  }
  if (conflicts)
    paths.append(path + "conflicts/");
  create(paths, done);
}
void WebDavClient::create(QStringList paths, Done done) {
  if (paths.isEmpty())
    return done({});
  auto url = target_.base;
  url.setPath(url.path() + paths.takeFirst());
  request("MKCOL", url, [=, this](DavResult r) {
    if (r.status == 405 || r.status == 201)
      return create(paths, done);
    if (r.status == 409 || r.status == 403 || r.status == 301)
      return request("PROPFIND", url, [=, this](DavResult check) {
        if (check.error.isEmpty())
          create(paths, done);
        else
          done(check);
      });
    if (r.error.isEmpty())
      r.error = "WebDAV 目录创建失败";
    done(r);
  });
}
void WebDavClient::get(Done done) {
  request("GET", target_.url("voicetype-sync.json"), done);
}
void WebDavClient::put(QString path, QByteArray body, QByteArray condition,
                       Done done) {
  request("PUT", target_.url(path), done, body, condition);
}
