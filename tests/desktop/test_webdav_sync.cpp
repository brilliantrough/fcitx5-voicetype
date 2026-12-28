#include "config/voice_config.h"
#include "sync/webdav_sync.h"
#include <QCoreApplication>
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

struct Mock : QTcpServer {
  QByteArray data;
  int puts = 0;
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
                auto header = buf.left(end).toLower();
                auto body = buf.mid(end + 4);
                for (auto line : header.split('\n'))
                  if (line.startsWith("content-length:") &&
                      line.mid(15).trimmed().toInt() > body.size())
                    return;
                int status = 200;
                QByteArray out;
                if (header.startsWith("put ")) {
                  CHECK(header.contains("if-none-match: *"));
                  ++puts;
                  data = body;
                  status = 201;
                } else if (data.isEmpty())
                  status = 404;
                else
                  out = data;
                s->write("HTTP/1.1 " + QByteArray::number(status) +
                         " Test\r\nConnection: close\r\nContent-Length: " +
                         QByteArray::number(out.size()) + "\r\n\r\n" + out);
                s->disconnectFromHost();
              });
    });
  }
};

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  Mock server;
  QTemporaryDir a, b;
  QString error;
  CHECK(VoiceConfig(a.path()).save(
      {{"schema_version", 1}, {"general", QJsonObject{{"context", "hello"}}}},
      error));
  CHECK(VoiceConfig(b.path()).save({{"schema_version", 1}}, error));
  auto run = [&](QString path) {
    WebDavSync client(path);
    QEventLoop loop;
    QObject::connect(&client, &WebDavSync::finished, &loop, [&](QString e) {
      CHECK(e.isEmpty());
      loop.quit();
    });
    QTimer::singleShot(5000, &loop, [] { qFatal("timeout"); });
    client.sync(QUrl(QString("http://127.0.0.1:%1/voicetype-sync.json")
                         .arg(server.serverPort())));
    loop.exec();
  };
  run(a.path());
  CHECK(server.puts == 1);
  run(b.path());
  CHECK(VoiceConfig(b.path()).root["general"].toObject()["context"] == "hello");
  run(a.path());
  CHECK(server.puts == 1);
}
