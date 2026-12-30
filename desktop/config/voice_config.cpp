#include "voice_config.h"
#include "secure_io.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>

// Mirror Source::parse in src/config.rs. Missing flags never enable uploads.
static bool validConfig(const QJsonObject &doc) {
  auto fields = [](const QJsonObject &obj, QJsonValue::Type type,
                   std::initializer_list<const char *> keys) {
    for (auto key : keys) {
      const auto v = obj.value(key);
      if (!v.isUndefined() &&
          (v.type() != type ||
           (type == QJsonValue::Double && v.toInteger(-1) < 0)))
        return false;
    }
    return true;
  };
  using V = QJsonValue;
  const auto g = doc["general"].toObject(), a = doc["asr"].toObject();
  const auto p = doc["polish"].toObject(), b = doc["corrections"].toObject();
  if (doc["schema_version"].toInt() != 1 ||
      !fields(doc, V::Object,
              {"general", "asr", "polish", "corrections", "ui"}) ||
      !fields(doc["ui"].toObject(), V::String,
              {"skin", "settings_theme", "preview_position"}) ||
      !fields(g, V::String,
              {"hotkey", "audio_device", "injection_mode", "context"}) ||
      !fields(g, V::Bool, {"audio_pre_roll"}) ||
      !fields(g, V::Array, {"hotwords"}) ||
      !fields(a, V::String, {"provider"}) ||
      !fields(a, V::Object,
              {"volcengine", "openai_realtime", "iflytek", "local_onnx"}) ||
      !fields(a["volcengine"].toObject(), V::String,
              {"ark_api_key", "speech_api_key", "plan_url", "speech_url",
               "resource_v2", "resource_v1"}) ||
      !fields(a["openai_realtime"].toObject(), V::String,
              {"endpoint", "api_key", "model", "language"}) ||
      !fields(a["iflytek"].toObject(), V::String,
              {"endpoint", "app_id", "api_key", "api_secret", "language"}) ||
      !fields(a["local_onnx"].toObject(), V::String,
              {"model_dir", "architecture", "device"}) ||
      !fields(a["local_onnx"].toObject(), V::Double, {"threads"}) ||
      !fields(p, V::Bool, {"enabled", "auto_retry"}) ||
      !fields(p, V::String, {"active_profile"}) ||
      !fields(p, V::Array, {"profiles"}) || !fields(b, V::Bool, {"enabled"}) ||
      !fields(b, V::Object, {"words"}))
    return false;
  for (const auto &word : g["hotwords"].toArray())
    if (!word.isString())
      return false;
  for (const auto &word : b["words"].toObject())
    if (!word.isString())
      return false;
  for (const auto &profile : p["profiles"].toArray()) {
    const auto obj = profile.toObject();
    if (!profile.isObject() ||
        !fields(obj, V::String,
                {"id", "name", "protocol", "base_url", "api_key", "model",
                 "thinking", "reasoning_effort", "system_prompt"}) ||
        !fields(obj, V::Double,
                {"thinking_budget", "max_tokens", "timeout_base_sec",
                 "timeout_max_sec"}))
      return false;
  }
  return true;
}

QJsonObject parseConfig(const QByteArray &data, QString &error) {
  const auto doc = QJsonDocument::fromJson(data).object();
  if (!validConfig(doc)) {
    error = "config.json 已损坏或版本不受支持，拒绝覆盖";
    return {};
  }
  return doc;
}

VoiceConfig::VoiceConfig(const QString &dir)
    : path(QDir(dir).filePath("config.json")),
      root(readConfigFile(path, error)) {}

bool VoiceConfig::unified() const {
#ifdef Q_OS_WIN
  return true;
#else
  return !root.isEmpty() || !error.isEmpty();
#endif
}

bool writeConfigFile(const QString &path, const QJsonObject &doc,
                     QString &error) {
  const auto data = QJsonDocument(doc).toJson();
  return writeOwnerOnlyFile(path, data, error);
}

bool VoiceConfig::save(const QJsonObject &next, QString &failure) {
  failure = error;
  if (!failure.isEmpty())
    return false;
  const auto current = readConfigFile(path, failure);
  if (!failure.isEmpty())
    return false;
  if (root != current || !validConfig(next)) {
    failure = "配置已更改或格式无效，请重新打开设置";
    return false;
  }
  if (!writeConfigFile(path, next, failure))
    return false;
  root = next;
  return true;
}

QString VoiceConfig::skin(const QSettings &settings) const {
  if (!unified())
    return settings.value("skin").toString();
  const auto id = root["ui"].toObject()["skin"].toString("classic");
  return id.contains('/') ? id : "builtin/" + id + ".json";
}

QString VoiceConfig::theme(const QSettings &settings) const {
  return unified() ? root["ui"].toObject()["settings_theme"].toString("auto")
                   : settings.value("settingsTheme", "auto").toString();
}

bool VoiceConfig::validPreviewPosition(const QString &mode) {
  return mode == "bar" || mode == "bottom" || mode == "caret" || mode == "off";
}

QString skinName(const QString &id) {
  return id.startsWith("builtin/") ? QFileInfo(id).completeBaseName() : id;
}

bool VoiceConfig::setUi(QSettings &settings, const QString &key,
                        const QString &value, QString &failure) {
  if (!unified()) {
    settings.setValue(key == "skin" ? "skin" : "settingsTheme", value);
    return true;
  }
  auto next = root;
  next["schema_version"] = 1;
  auto ui = next["ui"].toObject();
  ui[key] = key == "skin" ? skinName(value) : value;
  next["ui"] = ui;
  return save(next, failure);
}

std::optional<QJsonObject> readRegularJsonObject(const QString &path,
                                                 bool &exists) {
  const auto raw = readRegularFile(path, exists);
  if (!exists)
    return QJsonObject{};
  if (!raw)
    return std::nullopt;
  const auto doc = QJsonDocument::fromJson(*raw);
  if (!doc.isObject())
    return std::nullopt;
  return doc.object();
}
