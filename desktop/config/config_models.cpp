#include "config_models.h"
#include <QRegularExpression>
#include <algorithm>

constexpr auto kDefaultArkUrl =
    "https://ark.cn-beijing.volces.com/api/v3/chat/completions";
constexpr auto kDefaultOpenAiUrl = "https://api.openai.com/v1/chat/completions";
constexpr auto kDefaultAnthropicUrl = "https://api.anthropic.com/v1/messages";
RecentComparison RecentComparison::fromDelivery(const QString &raw,
                                                const QString &text,
                                                const QString &reason,
                                                quint64 ms) {
  RecentComparison recent;
  const QHash<QString, QString> labels{
      {"edited", "润色完成"},
      {"unchanged", "原文无需修改"},
      {"skipped", "跳过润色"},
      {"raw", "原文模式"},
      {"draft", "仅收到草稿"},
      {"timeout", "润色超时"},
      {"rejected", "未通过检查"},
      {"rejected:truncated", "输出被截断"},
      {"rejected:incomplete", "响应未正常结束"},
      {"rejected:thinking", "思考标签异常"},
      {"rejected:control", "含异常控制字符"},
      {"rejected:empty", "模型返回空内容"},
      {"config", "配置异常"},
      {"api", "接口异常"}};
  recent.raw = raw;
  recent.committed = text;
  const bool corrected = reason.startsWith("corrected:");
  const QString result = corrected ? reason.mid(10) : reason;
  recent.polishFailed = result == "timeout" || result == "api" ||
                        result == "config" || result == "rejected" ||
                        result.startsWith("rejected:");
  recent.summary = labels.value(result, "已用原文");
  if (corrected) {
    recent.summary = result == "raw" || result == "unchanged"
                         ? "错词已纠正"
                         : "已纠错 · " + recent.summary;
  }
  if (result != "raw" && result != "draft") {
    if (!corrected && result != "edited" && result != "unchanged")
      recent.summary += " · 已用原文";
    recent.summary +=
        QString(" · %1 秒").arg(static_cast<double>(ms) / 1000.0, 0, 'f', 2);
  }
  return recent;
}

QString normalizePolishEndpoint(const QString &protocol,
                                const QString &baseUrl) {
  QString raw = baseUrl.trimmed();
  if (raw.isEmpty()) {
    if (protocol == "openai_chat")
      return QString::fromLatin1(kDefaultOpenAiUrl);
    if (protocol == "anthropic_messages")
      return QString::fromLatin1(kDefaultAnthropicUrl);
    return QString::fromLatin1(kDefaultArkUrl);
  }
  if (raw.contains('?'))
    return raw;
  while (raw.endsWith('/'))
    raw.chop(1);
  if (protocol == "anthropic_messages") {
    if (raw.endsWith("/messages"))
      return raw;
    if (raw.endsWith("/v1"))
      return raw + "/messages";
    return raw + "/v1/messages";
  }
  if (raw.endsWith("/chat/completions"))
    return raw;
  return raw + "/chat/completions";
}

QString canonicalProtocol(const QString &raw) {
  const QString p = raw.trimmed();
  if (p == "openai_chat" || p == "openai")
    return QStringLiteral("openai_chat");
  if (p == "anthropic_messages" || p == "anthropic")
    return QStringLiteral("anthropic_messages");
  return QStringLiteral("volc_ark");
}

QString protocolShortLabel(const QString &proto) {
  if (proto == "openai_chat")
    return QStringLiteral("OpenAI Chat");
  if (proto == "anthropic_messages")
    return QStringLiteral("Anthropic Messages");
  return QStringLiteral("火山方舟");
}

QStringList splitHotwords(const QString &text) {
  const QStringList hotwordsList =
      text.split(QRegularExpression("[,，\\r\\n]+"), Qt::SkipEmptyParts);
  QStringList cleanWords;
  for (const auto &w : hotwordsList) {
    const QString t = w.trimmed();
    if (!t.isEmpty())
      cleanWords.append(t);
  }
  return cleanWords;
}

bool validWordBookObject(const QJsonObject &obj) {
  if (!obj["enabled"].isBool() || !obj["words"].isObject())
    return false;
  const auto words = obj["words"].toObject();
  return std::all_of(words.begin(), words.end(),
                     [](const QJsonValue &v) { return v.isString(); });
}

bool validWordBookTerm(const QString &text) {
  static const QRegularExpression term(
      R"(\A(?=.*\p{L})[\p{L}\p{N} _+.#-]{1,64}\z)");
  return term.match(text).hasMatch();
}
