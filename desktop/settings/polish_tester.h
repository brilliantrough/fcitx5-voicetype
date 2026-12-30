#pragma once
#include "config/config_models.h"
#include <QMap>
#include <QStringList>
#include <functional>

class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QObject;
class QPushButton;

namespace vt {
struct PolishOutcome {
  bool ok = false;
  QString text;
  QString error;
  quint64 elapsedMs = 0;
};

QString buildDefaultPolishPrompt(const QString &customPrompt,
                                 const QStringList &hotwords,
                                 const QMap<QString, QString> &hints);

QNetworkReply *
runPolishOnce(QNetworkAccessManager &network, const PolishProfile &profile,
              const QString &systemPrompt, const QString &rawText,
              QObject *context, std::function<void(const PolishOutcome &)> done,
              bool isProbe = false);
} // namespace vt

#ifndef VOICETYPE_FIXTURE
void testPolish(QNetworkAccessManager &network, const PolishProfile &profile,
                QPushButton *testPolishBtn, QLabel *testPolishStatus,
                std::function<bool()> sameProfile);
#endif
