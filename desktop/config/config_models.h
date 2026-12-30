#pragma once
#include <QJsonObject>
#include <QStringList>

struct RecentComparison {
  static RecentComparison fromDelivery(const QString &raw, const QString &text,
                                       const QString &reason, quint64 ms);
  QString summary;
  QString raw;
  QString committed;
  bool polishFailed = false;
};

struct QuickProfileItem {
  QString id;
  QString name;
  QString model;
  bool configured = false;
  bool active = false;
};

struct PolishProfile {
  QString id;
  QString name;
  QString protocol = QStringLiteral("volc_ark");
  QString baseUrl;
  QString apiKey;
  QString model;
  QString thinking = QStringLiteral("disabled");
  int thinkingBudget = 1024;
  QString reasoningEffort = QStringLiteral("default");
  int maxTokens = 0;
  int timeoutBaseSec = 15;
  int timeoutMaxSec = 60;
  QString systemPrompt;
};

QString normalizePolishEndpoint(const QString &protocol,
                                const QString &baseUrl);
QString canonicalProtocol(const QString &raw);
QString protocolShortLabel(const QString &proto);
QStringList splitHotwords(const QString &text);
bool validWordBookTerm(const QString &text);
bool validWordBookObject(const QJsonObject &obj);
