#include "sync_model.h"
#include "config/config_models.h"
#include "config/voice_config.h"
#ifdef Q_OS_WIN
#include "settings/platform_hooks.h"
#endif
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace SyncModel {
using Obj = QJsonObject;
static constexpr const char *providers[] = {"volcengine", "openai_realtime",
                                            "iflytek"};
#ifdef Q_OS_WIN
static constexpr const char *winFields[] = {
    "hotkey", "injection_mode", "audio_pre_roll", "preview_position"};
#endif

Obj project(const Obj &root) {
  const auto general = root["general"].toObject(), asr = root["asr"].toObject();
  Obj params;
  for (auto key : providers)
    params[key] = asr[key];
  params["local_onnx"] =
      Obj{{"architecture", asr["local_onnx"].toObject().value("architecture")}};
  Obj shared{
      {"hotwords", general["hotwords"].toArray()},
      {"context", general["context"].toString()},
      {"asr", params},
      {"polish_profiles", root["polish"].toObject()["profiles"].toArray()},
      {"corrections_words",
       root["corrections"].toObject()["words"].toObject()}};
  Obj own;
#ifdef Q_OS_WIN
  for (auto key : winFields)
    own[key] = general[key];
  own["preview_position"] = root["ui"].toObject().value("preview_position");
#endif
  return {{"sync_schema_version", 1},
          {"shared", shared},
          {"platforms", Obj{{platform, own}}}};
}

bool valid(const Obj &payload) {
  const auto shared = payload["shared"].toObject(),
             platforms = payload["platforms"].toObject();
  if (payload["sync_schema_version"].toInt() != 1 ||
      !payload["platforms"].isObject() || !shared["hotwords"].isArray() ||
      !shared["context"].isString() || !shared["asr"].isObject() ||
      !shared["polish_profiles"].isArray() ||
      !shared["corrections_words"].isObject())
    return false;
  for (auto key : {"linux", "windows"})
    if (platforms.contains(key) && !platforms[key].isObject())
      return false;
  QSet<QString> seen;
  for (auto item : shared["polish_profiles"].toArray()) {
    auto id = item.toObject()["id"].toString();
    if (id.trimmed().isEmpty() || id != id.trimmed() || seen.contains(id))
      return false;
    seen.insert(id);
  }
  seen.clear();
  const auto words = shared["corrections_words"].toObject();
  for (auto i = words.begin(); i != words.end(); ++i) {
    const auto key = i.key().toLower();
    if (!validWordBookTerm(i.key()) ||
        !validWordBookTerm(i.value().toString()) ||
        i.key() == i.value().toString() || seen.contains(key))
      return false;
    seen.insert(key);
  }
  auto general = platforms["windows"].toObject();
  Obj ui{{"preview_position", general.take("preview_position")}};
  general["hotwords"] = shared["hotwords"];
  Obj config{{"schema_version", 1},
             {"asr", shared["asr"]},
             {"general", general},
             {"ui", ui},
             {"polish", Obj{{"profiles", shared["polish_profiles"]}}}};
  QString error;
#ifdef Q_OS_WIN
  if (!validateWinImport(config, error))
    return false;
#endif
  return !parseConfig(QJsonDocument(config).toJson(), error).isEmpty();
}

Obj apply(Obj root, const Obj &payload) {
  const auto shared = payload["shared"].toObject(),
             params = shared["asr"].toObject();
  auto g = root["general"].toObject(), a = root["asr"].toObject(),
       p = root["polish"].toObject(), c = root["corrections"].toObject();
  g["hotwords"] = shared["hotwords"];
  g["context"] = shared["context"];
#ifdef Q_OS_WIN
  const auto own = payload["platforms"].toObject()[platform].toObject();
  auto ui = root["ui"].toObject();
  for (auto key : winFields)
    if (own.contains(key))
      (QString(key) == "preview_position" ? ui : g)[key] = own[key];
  root["ui"] = ui;
#endif
  for (auto key : providers)
    a[key] = params[key];
  auto onnx = a["local_onnx"].toObject();
  onnx["architecture"] = params["local_onnx"].toObject().value("architecture");
  a["local_onnx"] = onnx;
  c["words"] = shared["corrections_words"];
  auto profiles = shared["polish_profiles"].toArray();
  p["profiles"] = profiles;
  auto active = p["active_profile"].toString();
  bool found = false;
  QString configured;
  for (auto entry : profiles) {
    auto item = entry.toObject();
    found |= item["id"] == active;
    if (configured.isEmpty() &&
        !item["api_key"].toString().trimmed().isEmpty() &&
        !item["model"].toString().trimmed().isEmpty())
      configured = item["id"].toString();
  }
  if (profiles.isEmpty()) {
    p["active_profile"] = "";
    p["enabled"] = false;
  } else if (!found)
    p["active_profile"] = configured.isEmpty()
                              ? profiles.first().toObject()["id"].toString()
                              : configured;
  root["general"] = g;
  root["asr"] = a;
  root["polish"] = p;
  root["corrections"] = c;
  return root;
}

static Obj byId(const Obj &s, QStringList &order) {
  Obj result;
  for (auto item : s["polish_profiles"].toArray()) {
    auto id = item.toObject()["id"].toString();
    if (!order.contains(id))
      order.append(id);
    result[id] = item;
  }
  return result;
}
static Obj byTerm(const Obj &s) {
  Obj result;
  const auto words = s["corrections_words"].toObject();
  for (auto i = words.begin(); i != words.end(); ++i)
    result[i.key().toLower()] = Obj{{i.key(), i.value()}};
  return result;
}

Obj merge(const Obj &base, const Obj &local, const Obj &remote, bool newer,
          bool &conflict) {
  conflict = false;
  auto choose = [&](QJsonValue b, QJsonValue l, QJsonValue r) {
    if (l == b || l == r)
      return r;
    if (r == b)
      return l;
    conflict = true;
    return newer ? l : r;
  };
  const auto b = base["shared"].toObject(), l = local["shared"].toObject(),
             r = remote["shared"].toObject();
  auto result = remote, out = r;
  out["context"] = choose(b["context"].toString(), l["context"], r["context"]);
  const auto ba = b["asr"].toObject(), la = l["asr"].toObject(),
             ra = r["asr"].toObject();
  auto params = ra;
  // First join: an untouched settings form serializes blank provider groups.
  // Once a baseline exists, clearing a group is an intentional edit.
  auto emptyProvider = [](const Obj &obj) {
    for (auto value : obj)
      if (!value.isString() || !value.toString().trimmed().isEmpty())
        return false;
    return true;
  };
  for (auto key : providers) {
    if (base.isEmpty() && la.contains(key) && ra.contains(key) &&
        emptyProvider(la[key].toObject()) != emptyProvider(ra[key].toObject()))
      params[key] = emptyProvider(la[key].toObject()) ? ra[key] : la[key];
    else
      params[key] = choose(ba[key], la[key], ra[key]);
  }
  auto arch = [](const Obj &a) {
    return a["local_onnx"].toObject().value("architecture");
  };
  auto onnx = ra["local_onnx"].toObject();
  onnx["architecture"] = choose(arch(ba), arch(la), arch(ra));
  params["local_onnx"] = onnx;
  out["asr"] = params;
  QJsonArray hot;
  auto old = b["hotwords"].toArray(), left = l["hotwords"].toArray(),
       right = r["hotwords"].toArray();
  for (auto list : {right, left})
    for (auto item : list)
      if (!hot.contains(item) &&
          (!old.contains(item) ||
           (left.contains(item) && right.contains(item))))
        hot.append(item);
  out["hotwords"] = hot;
  QStringList order;
  const auto rp = byId(r, order), lp = byId(l, order), bp = byId(b, order);
  QJsonArray profiles;
  auto starter = [](const Obj &profile) {
    auto id = profile["id"].toString();
    return (id == "volc_ark" || id == "openai_chat" ||
            id == "anthropic_messages") &&
           profile["api_key"].toString().isEmpty() &&
           profile["model"].toString().isEmpty() &&
           profile["base_url"].toString().isEmpty() &&
           profile["system_prompt"].toString().isEmpty();
  };
  for (auto id : order) {
    auto item = choose(bp[id], lp[id], rp[id]);
    if (base.isEmpty() && lp.contains(id) && rp.contains(id)) {
      auto leftBlank = starter(lp[id].toObject()),
           rightBlank = starter(rp[id].toObject());
      if (leftBlank != rightBlank)
        item = leftBlank ? rp[id] : lp[id];
    }
    if (!item.isUndefined())
      profiles.append(item);
  }
  out["polish_profiles"] = profiles;
  const auto bw = byTerm(b), lw = byTerm(l), rw = byTerm(r);
  Obj words;
  auto keys = lw.keys() + rw.keys();
  keys.removeDuplicates();
  for (auto k : keys) {
    const auto item = choose(bw[k], lw[k], rw[k]).toObject();
    if (!item.isEmpty())
      words.insert(item.begin().key(), item.begin().value());
  }
  out["corrections_words"] = words;
  result["shared"] = out;
  auto blocks = remote["platforms"].toObject();
  auto own = blocks[platform].toObject();
#ifdef Q_OS_WIN
  const auto before = base["platforms"].toObject()[platform].toObject(),
             now = local["platforms"].toObject()[platform].toObject();
  const Obj defaults{{"hotkey", "F8"},
                     {"injection_mode", "unicode"},
                     {"audio_pre_roll", false},
                     {"preview_position", "bar"}};
  for (auto k : winFields) {
    // On first join, two explicit settings share the factory default as base.
    auto initial = base.isEmpty() && now.contains(k) && own.contains(k)
                       ? defaults[k]
                       : before[k];
    own[k] = choose(initial, now[k], own.value(k));
  }
#endif
  blocks[platform] = own;
  result["platforms"] = blocks;
  return result;
}
QString conflictName(const QByteArray &bytes, const QString &updated) {
  auto stamp = QDateTime::fromString(updated, Qt::ISODateWithMs)
                   .toUTC()
                   .toString("yyyyMMdd-HHmmss");
  return "sync-conflict-" + stamp + "-" + platform + "-" +
         QCryptographicHash::hash(bytes, QCryptographicHash::Sha256)
             .toHex()
             .left(8) +
         ".json";
}
} // namespace SyncModel
