#include "polish_tester.h"
#ifndef VOICETYPE_FIXTURE
#include "config/config_models.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QNetworkReply>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <algorithm>
void testPolish(QNetworkAccessManager &network, const PolishProfile &profile,
                QPushButton *testPolishBtn, QLabel *testPolishStatus,
                std::function<bool()> sameProfile) {
  const auto &proto = profile.protocol;
  const auto &baseUrl = profile.baseUrl;
  const auto &apiKey = profile.apiKey;
  const auto &model = profile.model;
  if (apiKey.isEmpty() || model.isEmpty()) {
    testPolishStatus->setText("请先填写 API Key 和模型名称");
    return;
  }
  if (!baseUrl.isEmpty() && !baseUrl.startsWith("https://") &&
      !baseUrl.startsWith("http://")) {
    testPolishStatus->setText("Base URL 必须以 https:// 或 http:// 开头");
    return;
  }
  const QString endpoint = normalizePolishEndpoint(proto, baseUrl);
  QNetworkRequest req{QUrl(endpoint)};
  req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  req.setTransferTimeout(std::clamp(profile.timeoutMaxSec, 5, 60) * 1000);

  QJsonObject body;
  const QString sys =
      QStringLiteral("原样返回用户的中文短句，去掉语气词，只输出单行正文。");
  const QString sample = QStringLiteral("呃，测试连接 128。");
  const QString thinking = profile.thinking;

  if (proto == "anthropic_messages") {
    req.setRawHeader("x-api-key", apiKey.toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");
    int maxTokens = profile.maxTokens > 0 ? profile.maxTokens : 2048;
    body["model"] = model;
    body["system"] = sys;
    body["messages"] =
        QJsonArray{QJsonObject{{"role", "user"}, {"content", sample}}};
    if (thinking == "enabled") {
      const int budget = std::max(1024, profile.thinkingBudget);
      maxTokens = std::max(maxTokens, budget + 1024);
      body["thinking"] =
          QJsonObject{{"type", "enabled"}, {"budget_tokens", budget}};
    }
    body["max_tokens"] = maxTokens;
  } else {
    req.setRawHeader("Authorization", "Bearer " + apiKey.toUtf8());
    body["model"] = model;
    body["messages"] = QJsonArray{
        QJsonObject{{"role", "system"}, {"content", sys}},
        QJsonObject{{"role", "user"}, {"content", sample}},
    };
    if (proto == "volc_ark" &&
        (thinking == "disabled" || thinking == "enabled" || thinking == "auto"))
      body["thinking"] = QJsonObject{{"type", thinking}};
    if (proto == "openai_chat" && thinking == "enabled") {
      const QString effort = profile.reasoningEffort;
      if (!effort.isEmpty() && effort != "default")
        body["reasoning_effort"] = effort;
    }
    if (profile.maxTokens > 0)
      body["max_tokens"] = profile.maxTokens;
  }

  testPolishBtn->setEnabled(false);
  testPolishStatus->setText("正在请求 " + endpoint + " …");
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  auto *reply =
      network.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
  QObject::connect(
      reply, &QNetworkReply::finished, testPolishBtn,
      [testPolishBtn, testPolishStatus = QPointer<QLabel>(testPolishStatus),
       reply, proto, timer, sameProfile] {
        reply->deleteLater();
        testPolishBtn->setEnabled(true);
        if (!testPolishStatus || !sameProfile())
          return;
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto payload = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
          const QString snippet =
              QString::fromUtf8(payload.left(180)).simplified();
          testPolishStatus->setText(
              QString("连接失败（HTTP %1）：%2")
                  .arg(status)
                  .arg(snippet.isEmpty() ? reply->errorString() : snippet));
          return;
        }
        const auto obj = QJsonDocument::fromJson(payload).object();
        QString text;
        if (proto == "anthropic_messages") {
          for (const auto &blk : obj["content"].toArray()) {
            if (blk.toObject()["type"].toString() == "text")
              text += blk.toObject()["text"].toString();
          }
        } else {
          text = obj["choices"]
                     .toArray()
                     .at(0)
                     .toObject()["message"]
                     .toObject()["content"]
                     .toString();
        }
        text = text.trimmed();
        static const QRegularExpression thinkBlock(
            R"(\A<(?:think|thinking)>[\s\S]*?</(?:think|thinking)>\s*)");
        text.remove(thinkBlock);
        text = text.trimmed();
        if (text.isEmpty()) {
          testPolishStatus->setText(
              "已收到 200 响应，但未解析出正文，请核对协议与模型名");
        } else {
          testPolishStatus->setText(
              QString("连接成功（%1 秒）→ %2")
                  .arg(timer->elapsed() / 1000.0, 0, 'f', 2)
                  .arg(text.left(60)));
        }
      });
}

#endif
