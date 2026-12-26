#include "quick_ops.h"
#include "secure_io.h"
#include "voice_config.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>

namespace vt {
bool hasActiveProfile(const QString &dir) {
  const auto profiles = readQuickProfiles(dir);
  return std::any_of(profiles.cbegin(), profiles.cend(),
                     [](const auto &p) { return p.active && p.configured; });
}

static QString ensureSlash(QString dir) {
  if (!dir.endsWith('/'))
    dir += '/';
  return dir;
}

static bool updateField(VoiceConfig &source, const QString &section,
                        const QString &key, const QJsonValue &value,
                        QString &error) {
  auto doc = source.root;
  doc["schema_version"] = 1;
  auto obj = doc.value(section).toObject();
  obj[key] = value;
  doc[section] = obj;
  return source.save(doc, error);
}

std::optional<bool> readPolishEnabled(const QString &dir) {
  const VoiceConfig source(dir);
  if (!source.error.isEmpty())
    return {};
  if (source.unified())
    return source.root["polish"].toObject()["enabled"].toBool();
  return QFileInfo::exists(ensureSlash(dir) + "polish.enabled");
}

bool togglePolishEnabled(const QString &dir, bool enabled, QString &error) {
  VoiceConfig source(dir);
  if (source.unified())
    return updateField(source, "polish", "enabled", enabled, error);
  QFile flag(ensureSlash(dir) + "polish.enabled");
  if (enabled == flag.exists())
    return true;
  if (enabled ? (QFileInfo::exists(ensureSlash(dir) + "ark.json") &&
                 flag.open(QIODevice::WriteOnly | QIODevice::NewOnly))
              : flag.remove())
    return true;
  error = "无法切换 AI 润色";
  return false;
}

static std::optional<QJsonObject> quickProfiles(const VoiceConfig &source) {
  if (!source.error.isEmpty())
    return {};
  if (source.unified()) {
    const auto polish = source.root["polish"].toObject();
    if (!polish.contains("profiles"))
      return {};
    return polish;
  }
  bool exists = false;
  const auto obj = readRegularJsonObject(
      QFileInfo(source.path).dir().filePath("ark.json"), exists);
  return exists ? obj : std::nullopt;
}

QList<QuickProfileItem> readQuickProfiles(const QString &voiceConfigDir) {
  QList<QuickProfileItem> out;
  const auto obj = quickProfiles(VoiceConfig(voiceConfigDir));
  if (!obj)
    return out;
  if (obj->contains("profiles") && (*obj)["profiles"].isArray()) {
    const QString activeId = (*obj)["active_profile"].toString().trimmed();
    const auto arr = (*obj)["profiles"].toArray();
    for (int i = 0; i < arr.size(); ++i) {
      if (!arr[i].isObject())
        continue;
      const auto p = arr[i].toObject();
      QuickProfileItem item;
      item.id = p["id"].toString().trimmed();
      if (item.id.isEmpty())
        continue;
      item.protocol = canonicalProtocol(p["protocol"].toString());
      item.name = p["name"].toString().trimmed();
      if (item.name.isEmpty())
        item.name = protocolShortLabel(item.protocol);
      item.model = p["model"].toString().trimmed();
      item.configured =
          !p["api_key"].toString().trimmed().isEmpty() && !item.model.isEmpty();
      item.active = activeId.isEmpty() ? out.isEmpty() : (item.id == activeId);
      out.append(item);
    }
    return out;
  }
  // Legacy flat ark.json
  QuickProfileItem legacy;
  legacy.protocol = canonicalProtocol((*obj)["protocol"].toString());
  legacy.id = legacy.protocol;
  legacy.name = protocolShortLabel(legacy.protocol);
  legacy.model = (*obj)["model"].toString().trimmed();
  legacy.configured = !(*obj)["api_key"].toString().trimmed().isEmpty() &&
                      !legacy.model.isEmpty();
  legacy.active = true;
  out.append(legacy);
  return out;
}

bool switchActivePolishProfile(const QString &voiceConfigDir,
                               const QString &profileId, QString &error) {
  const QString targetId = profileId.trimmed();
  if (targetId.isEmpty()) {
    error = "无效的润色实例 ID";
    return false;
  }
  VoiceConfig source(voiceConfigDir);
  auto obj = quickProfiles(source);
  if (!obj) {
    error = "请先在详细设置中配置 AI 润色";
    return false;
  }
  if (!obj->contains("profiles") || !(*obj)["profiles"].isArray()) {
    return true;
  }
  const auto arr = (*obj)["profiles"].toArray();
  const bool found =
      std::any_of(arr.begin(), arr.end(), [&](const QJsonValue &v) {
        return v.isObject() &&
               v.toObject()["id"].toString().trimmed() == targetId;
      });
  if (!found) {
    error = "未找到指定的润色实例";
    return false;
  }
  if (source.unified())
    return updateField(source, "polish", "active_profile", targetId, error);
  const QString path = ensureSlash(voiceConfigDir) + "ark.json";
  (*obj)["active_profile"] = targetId;
  return writeOwnerOnlyFile(
      path, QJsonDocument(*obj).toJson(QJsonDocument::Indented), error);
}

std::optional<bool> readWordBookEnabled(const QString &voiceConfigDir) {
  const VoiceConfig source(voiceConfigDir);
  if (!source.error.isEmpty())
    return {};
  if (source.unified())
    return source.root["corrections"].toObject()["enabled"].toBool();
  bool exists = false;
  const auto obj = readRegularJsonObject(
      ensureSlash(voiceConfigDir) + "corrections.json", exists);
  if (!obj)
    return std::nullopt;
  if (!exists)
    return true;
  if (!validWordBookObject(*obj))
    return std::nullopt;
  return (*obj)["enabled"].toBool();
}

bool toggleWordBookEnabled(const QString &voiceConfigDir, bool enabled,
                           QString &error) {
  VoiceConfig source(voiceConfigDir);
  if (source.unified())
    return updateField(source, "corrections", "enabled", enabled, error);
  const QString path = ensureSlash(voiceConfigDir) + "corrections.json";
  bool exists = false;
  auto obj = readRegularJsonObject(path, exists);
  if (!obj) {
    error = "无法读取 corrections.json，为避免覆盖未修改";
    return false;
  }
  if (!exists) {
    obj = QJsonObject{{"enabled", enabled}, {"words", QJsonObject{}}};
  } else {
    if (!validWordBookObject(*obj)) {
      error = "corrections.json 格式损坏，为避免覆盖未修改";
      return false;
    }
    (*obj)["enabled"] = enabled;
  }
  return writeOwnerOnlyFile(
      path, QJsonDocument(*obj).toJson(QJsonDocument::Indented), error);
}
} // namespace vt
